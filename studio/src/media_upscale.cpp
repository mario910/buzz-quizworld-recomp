#include "media_upscale.h"
#include "media_tools.h"
#include "pack_builder.h"
#include "pack_format.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <cmath>

static void initializeUpscaleResources() { Q_INIT_RESOURCE(studio_upscale); }

namespace studio {
QString upscaleText(const char *source) { return QCoreApplication::translate("MediaUpscale", source); }

namespace {
QString tr(const char *text) { return upscaleText(text); }

#ifdef Q_OS_WIN
constexpr auto esrganName = "realesrgan-ncnn-vulkan.exe";
constexpr auto esrganPlatform = "windows";
constexpr auto esrganDigest = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";
constexpr qint64 esrganBytes = 45474481;
#else
constexpr auto esrganName = "realesrgan-ncnn-vulkan";
constexpr auto esrganPlatform = "ubuntu";
constexpr auto esrganDigest = "e5aa6eb131234b87c0c51f82b89390f5e3e642b7b70f2b9bbe95b6a285a40c96";
constexpr qint64 esrganBytes = 46931474;
#endif
constexpr auto esrganModel = "realesrgan-x4plus";
constexpr auto basicWeights = "realbasicvsr.pth";
constexpr auto basicDigest = "52f77c2c835aaa3fe675b3959b2f85010a6c6f63f77f7e279394646e55a4e376";
constexpr qint64 basicBytes = 148239017;

bool readyEsrgan(const QString &executable) {
    if (executable.isEmpty() || !QFileInfo(executable).isExecutable())
        return false;
    const auto models = QFileInfo(executable).dir().filePath(QString("models/") + esrganModel);
    return QFileInfo(models + ".param").isFile() && QFileInfo(models + ".bin").isFile();
}

QByteArray run(const QString &executable, const QStringList &args, const std::atomic_bool *cancel,
               int timeout = 30 * 60 * 1000, bool python = false) {
    pack::checkCancelled(cancel);
    QProcess process;
    if (python && qEnvironmentVariableIsSet("APPIMAGE")) {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.remove("LD_LIBRARY_PATH");
        process.setProcessEnvironment(environment);
    }
    process.start(executable, args);
    if (!process.waitForStarted(5000))
        pack::fail(tr("Nie można uruchomić narzędzia %1.").arg(QFileInfo(executable).fileName()));
    QElapsedTimer elapsed;
    elapsed.start();
    QByteArray output, error;
    do {
        process.waitForFinished(100);
        output = (output + process.readAllStandardOutput()).right(16384);
        error = (error + process.readAllStandardError()).right(16384);
        if ((cancel && cancel->load()) || elapsed.elapsed() > timeout) {
            process.kill();
            process.waitForFinished(5000);
            pack::checkCancelled(cancel);
            pack::fail(tr("Przekroczono czas przetwarzania mediów."));
        }
    } while (process.state() != QProcess::NotRunning);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode())
        pack::fail(tr("Narzędzie %1 nie przetworzyło pliku.").arg(QFileInfo(executable).fileName()) +
                   '\n' + QString::fromUtf8(error.trimmed()).right(1000));
    return output;
}

void download(const QString &url, const QString &path, const QByteArray &expectedDigest, qint64 maxBytes,
              const std::atomic_bool &cancel, qint64 expectedBytes = 0) {
    pack::checkCancelled(&cancel);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        pack::fail(tr("Nie można utworzyć folderu silnika."));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        pack::fail(file.errorString());
    QNetworkAccessManager network;
    QNetworkRequest request{QUrl(url)};
    request.setTransferTimeout(30000);
    auto *reply = network.get(request);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QEventLoop loop;
    QTimer poll;
    qint64 size = 0;
    bool invalid = false;
    const auto read = [&] {
        const auto bytes = reply->readAll();
        size += bytes.size();
        if (size > maxBytes || file.write(bytes) != bytes.size()) {
            invalid = true;
            reply->abort();
            return;
        }
        hash.addData(bytes);
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, read);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (cancel.load())
            reply->abort();
    });
    poll.start(100);
    if (!reply->isFinished())
        loop.exec();
    pack::checkCancelled(&cancel);
    if (reply->bytesAvailable())
        read();
    if (invalid || reply->error() != QNetworkReply::NoError || (expectedBytes && size != expectedBytes) ||
        hash.result().toHex() != expectedDigest || !file.commit())
        pack::fail(tr("Nie udało się pobrać lub zweryfikować pliku silnika: %1.").arg(QFileInfo(path).fileName()));
}

QString installEsrgan(const std::atomic_bool &cancel) {
    QTemporaryDir temp;
    if (!temp.isValid())
        pack::fail(tr("Nie można utworzyć folderu tymczasowego."));
    const auto archivePath = temp.filePath("realesrgan.zip");
    const auto url = QString("https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/"
                             "realesrgan-ncnn-vulkan-20220424-%1.zip").arg(esrganPlatform);
    download(url, archivePath, esrganDigest, esrganBytes, cancel, esrganBytes);
    pack::Archive archive(archivePath);
    const auto root = upscaleEngineDirectory().filePath("realesrgan");
    const auto model = QString("models/") + esrganModel;
    if (!QDir().mkpath(root + "/models"))
        pack::fail(tr("Nie można utworzyć folderu silnika."));
    QStringList members{model + ".param", model + ".bin"};
#ifdef Q_OS_WIN
    members << "vcomp140.dll";
#endif
    // Publish the executable last so a failed extraction can be retried.
    members << esrganName;
    for (const auto &name : members) {
        pack::checkCancelled(&cancel);
        QSaveFile file(QDir(root).filePath(name));
        const auto data = archive.readDeflated(name);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
            pack::fail(file.errorString());
    }
    const auto binary = QDir(root).filePath(esrganName);
#ifndef Q_OS_WIN
    if (!QFile::setPermissions(binary, QFile::permissions(binary) | QFileDevice::ExeOwner))
        pack::fail(tr("Nie można uruchomić narzędzia %1.").arg(esrganName));
#endif
    return binary;
}

struct Source {
    const char *path;
    const char *digest;
};
constexpr Source basicSources[] = {
    {"editors/real_basicvsr/real_basicvsr_net.py", "9b66b81031e2dc196eaadd4877d56aedda181efe50051222bd1cb275d3efdfaf"},
    {"editors/basicvsr/basicvsr_net.py", "fbe7f1c5add38df66458a54ed4d6f1da9ef623708705a97e026a72453f9ec8a0"},
    {"archs/upsample.py", "32201c70d3857c03e0d3ba10ad0f9c4ab75a6e81e7b812283aeb98b7e88b2d52"},
    {"archs/sr_backbone.py", "ad0ca58da2093bc14f00afc64825631c0fabb1d12431f93ebe0cd4be9c2b7a51"},
    {"utils/flow_warp.py", "f87e93eb830818a80572a7c2b492150a42b1e9eb9a2cd7deecba2abdbacf18fa"},
};
QDir basicDirectory() { return QDir(upscaleEngineDirectory().filePath("realbasicvsr")); }

QString checkBasicVsr(const std::atomic_bool &cancel, bool allowDownload) {
    const auto root = basicDirectory();
    for (const auto &source : basicSources) {
        const auto path = root.filePath(QFileInfo(source.path).fileName());
        QFile file(path);
        if (file.open(QIODevice::ReadOnly) && file.size() <= 65536 &&
            QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex() == source.digest)
            continue;
        if (!allowDownload)
            pack::fail(tr("RealBasicVSR wymaga pobrania modelu."));
        download(QString("https://raw.githubusercontent.com/open-mmlab/mmagic/"
                         "0a560bba9b79ebe78574e1d4cbbdd0e798e63568/mmagic/models/") + source.path,
                 path, source.digest, 65536, cancel);
    }
    const auto weights = root.filePath(basicWeights);
    QFile file(weights);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    bool valid = file.size() == basicBytes && file.open(QIODevice::ReadOnly);
    if (valid) {
        while (!file.atEnd()) {
            pack::checkCancelled(&cancel);
            const auto part = file.read(1024 * 1024);
            if (part.isEmpty()) {
                valid = false;
                break;
            }
            hash.addData(part);
        }
        valid = valid && hash.result().toHex() == basicDigest;
    }
    if (!valid) {
        if (!allowDownload)
            pack::fail(tr("RealBasicVSR wymaga pobrania modelu."));
        file.close();
        download("https://download.openmmlab.com/mmediting/restorers/real_basicvsr/"
                 "realbasicvsr_c64b20_1x30x8_lr5e-5_150k_reds_20211104-52f77c2c.pth",
                 weights, basicDigest, basicBytes, cancel, basicBytes);
    }
    return root.absolutePath();
}

struct VideoInfo {
    QSize size;
    QString sar = "1/1";
    double duration = 0;
};
VideoInfo probeVideo(const QString &path, const QString &ffprobe, const std::atomic_bool *cancel) {
    if (ffprobe.isEmpty())
        return {};
    const auto json = run(ffprobe, {"-v", "error", "-protocol_whitelist", "file,pipe", "-select_streams", "v:0", "-show_entries",
                                   "stream=width,height,sample_aspect_ratio:format=duration",
                                   "-of", "json", path}, cancel, 15000);
    const auto object = QJsonDocument::fromJson(json).object();
    const auto streams = object["streams"].toArray();
    const auto video = streams.isEmpty() ? QJsonObject() : streams.first().toObject();
    VideoInfo info;
    info.size = {video["width"].toInt(), video["height"].toInt()};
    info.duration = object["format"].toObject()["duration"].toString().toDouble();
    static const QRegularExpression ratio("^[1-9][0-9]{0,4}:[1-9][0-9]{0,4}$");
    if (auto sar = video["sample_aspect_ratio"].toString(); ratio.match(sar).hasMatch())
        info.sar = sar.replace(':', '/');
    return info;
}

QString cacheKey(const UpscaleInput &input, const QString &model, const std::atomic_bool &cancel) {
    QFile f(input.path);
    if (!f.open(QIODevice::ReadOnly))
        pack::fail(f.errorString());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData((model + (input.video ? "/video-v1" : "/image-v1")).toUtf8());
    while (!f.atEnd()) {
        pack::checkCancelled(&cancel);
        const auto part = f.read(1024 * 1024);
        if (part.isEmpty())
            pack::fail(f.errorString());
        hash.addData(part);
    }
    return QString::fromLatin1(hash.result().toHex());
}

void esrgan(const QString &binary, const QString &source, const QString &output, const std::atomic_bool &cancel) {
    run(binary, {"-i", source, "-o", output, "-m", QFileInfo(binary).dir().filePath("models"),
                 "-n", esrganModel, "-s", "4", "-f", "png"}, &cancel);
}

void upscaleImage(const QString &binary, const QString &source, const QDir &temp, const QString &output,
                  const std::atomic_bool &cancel) {
    QImageReader reader(source);
    reader.setAutoTransform(true);
    const auto size = reader.size();
    // Keep x4 PNG results readable by Qt even when the low-resolution filter is disabled.
    constexpr int maxInputDimension = 1280;
    if (std::max(size.width(), size.height()) > maxInputDimension) {
        const auto scaled = size.scaled(maxInputDimension, maxInputDimension, Qt::KeepAspectRatio);
        reader.setScaledSize(scaled.expandedTo(QSize(1, 1)));
    }
    const auto image = reader.read();
    const auto path = temp.filePath("image.png");
    if (image.isNull() || !image.save(path))
        pack::fail(tr("Nie można odczytać obrazka."));
    esrgan(binary, path, output, cancel);
    if (!QImageReader(output).canRead())
        pack::fail(tr("Silnik nie zapisał poprawnego obrazu."));
}

void upscaleVideo(const QString &ffmpeg, const QString &binary, const QString &python, const QString &modelPath,
                  const QString &source, const VideoInfo &info, const QDir &temp, const QString &output,
                  const std::atomic_bool &cancel) {
    if (info.duration > 120.01)
        pack::fail(tr("Film przekracza 120 sekund."));
    const auto in = temp.filePath("in"), out = temp.filePath("out");
    if (!QDir().mkpath(in) || !QDir().mkpath(out))
        pack::fail(tr("Nie można utworzyć folderu tymczasowego."));
    // Match the pack's timeline. Cap working frame sizes before restoration to bound memory and disk use.
    const QString fps = "30000/1001";
    const QStringList base{"-nostdin", "-v", "error", "-y", "-protocol_whitelist", "file,pipe"};
    run(ffmpeg, base + QStringList{"-i", source, "-map", "0:v:0", "-an", "-t", "120",
                 "-vf", "fps=" + fps + ",scale=w='min(iw,640)':h='min(ih,368)':force_original_aspect_ratio=decrease",
                 "-threads", "1", QDir(in).filePath("%06d.png")}, &cancel);
    const QStringList png{"*.png"};
    const auto frames = QDir(in).entryList(png, QDir::Files, QDir::Name);
    if (frames.isEmpty())
        pack::fail(tr("Film nie zawiera klatek do przetworzenia."));
    if (python.isEmpty())
        esrgan(binary, in, out, cancel);
    else {
        QFile resource(":/upscale/realbasicvsr.py");
        const auto runner = temp.filePath("realbasicvsr.py");
        QFile script(runner);
        if (!resource.open(QIODevice::ReadOnly) || !script.open(QIODevice::WriteOnly) ||
            script.write(resource.readAll()) <= 0 || !script.flush())
            pack::fail(tr("Nie można uruchomić RealBasicVSR."));
        script.close();
        run(python, {"-B", runner, modelPath, in, out}, &cancel, 30 * 60 * 1000, true);
    }
    if (QDir(out).entryList(png, QDir::Files, QDir::Name) != frames)
        pack::fail(tr("Silnik nie zapisał wszystkich klatek filmu."));
    // Preserve the display aspect of the original stream, including non-square pixels.
    const auto filter = "scale=w='min(iw,1280)':h='min(ih,960)':force_original_aspect_ratio=decrease:"
                        "force_divisible_by=2,setsar=sar=" + info.sar + ":max=65535";
    run(ffmpeg, base + QStringList{"-framerate", fps, "-i", QDir(out).filePath("%06d.png"), "-i", source,
             "-map", "0:v:0", "-map", "1:a:0?", "-vf", filter, "-c:v", "libx264", "-pix_fmt", "yuv420p",
             "-preset", "fast", "-crf", "18", "-maxrate", "6M", "-bufsize", "12M",
             "-c:a", "aac", "-b:a", "192k", "-af", "apad", "-shortest", "-t", "120",
             "-movflags", "+faststart", output}, &cancel);
    if (QFileInfo(output).size() <= 0 || QFileInfo(output).size() > pack::MaxMovieMediaBytes)
        pack::fail(tr("Silnik nie zapisał poprawnego filmu."));
}
} // namespace

QString realEsrganExecutable() {
    const auto inGame = QDir(gameDirectory()).filePath(QString("runtime/textures/upscaler/") + esrganName);
    const auto managed = upscaleEngineDirectory().filePath(QString("realesrgan/") + esrganName);
    for (const auto &path : {managed, gameDirectory().isEmpty() ? QString() : inGame,
                            QStandardPaths::findExecutable(esrganName)})
        if (readyEsrgan(path))
            return path;
    return {};
}

bool realBasicVsrDownloaded() {
    const auto root = basicDirectory();
    return QFileInfo(root.filePath(basicWeights)).size() == basicBytes &&
           std::all_of(std::begin(basicSources), std::end(basicSources), [&](const auto &source) {
               return QFileInfo(root.filePath(QFileInfo(source.path).fileName())).isFile();
           });
}

UpscaleFootprint upscaleInstallFootprint(const UpscaleOptions &options) {
    UpscaleFootprint size;
    if (options.installBasicRuntime)
        size = upscaleRuntimeFootprint(*options.installBasicRuntime);
    if (options.installEsrgan)
        size.add({(esrganBytes + 999999) / 1000000, 42, 100});
    if (options.downloadBasicVsr)
        size.add({149, 149, 150});
    return size;
}

QString mediaProbeExecutable(const QString &ffmpeg) {
    if (ffmpeg.isEmpty())
        return {};
#ifdef Q_OS_WIN
    const auto name = QStringLiteral("ffprobe.exe");
#else
    const auto name = QStringLiteral("ffprobe");
#endif
    const auto beside = QFileInfo(ffmpeg).dir().filePath(name);
    return QFileInfo(beside).isExecutable() ? beside : QStandardPaths::findExecutable(name);
}

QSize mediaResolution(const UpscaleInput &input, const QString &ffprobe, const std::atomic_bool *cancel) {
    if (!input.video)
        return QImageReader(input.path).size();
    try {
        return probeVideo(input.path, ffprobe, cancel).size;
    } catch (const std::exception &) {
        return {};
    }
}

bool isLowResolution(const QSize &size) {
    return !size.isEmpty() && std::max(size.width(), size.height()) < 640;
}

UpscaleResult upscaleMedia(const QVector<UpscaleInput> &files, const UpscaleOptions &options,
                           const QString &ffmpeg, const std::atomic_bool &cancel,
                           const std::function<void(int, int)> &progress, const std::function<void(UpscaleStage)> &stage) {
    UpscaleResult result;
    QString esrganBinary = realEsrganExecutable(), basicModelPath;
    QString python = options.python;
    bool esrganAttempted = false, basicAttempted = false;
    QString esrganError, basicError;
    const auto ffprobe = mediaProbeExecutable(ffmpeg);
    initializeUpscaleResources();
    const auto cache = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/upscaled-media");
    if (!QDir().mkpath(cache.absolutePath())) {
        result.errors << tr("Nie można utworzyć folderu dla poprawionych mediów.");
        result.failed = int(files.size());
        return result;
    }
    int done = 0;
    for (const auto &input : files) {
        if (cancel.load())
            break;
        try {
            const bool basic = input.video && options.videoModel == VideoUpscaler::RealBasicVsr;
            VideoInfo info;
            if (input.video) {
                if (ffprobe.isEmpty())
                    pack::fail(tr("Przetwarzanie filmów wymaga FFmpeg i FFprobe."));
                info = probeVideo(input.path, ffprobe, &cancel);
            } else
                info.size = mediaResolution(input, {});
            if (info.size.isEmpty())
                pack::fail(tr("Nie można odczytać rozdzielczości pliku."));
            if (options.lowResolutionOnly && !isLowResolution(info.size)) {
                ++result.skipped;
                progress(++done, int(files.size()));
                continue;
            }

            const auto target = cache.filePath(cacheKey(input, basic ? "realbasicvsr-x4" : "realesrgan-x4plus", cancel) +
                                               (input.video ? ".mp4" : ".png"));
            if (QFileInfo(target).size() <= 0) {
                if (basic && !basicAttempted) {
                    basicAttempted = true;
                    try {
                        if (options.python.isEmpty())
                            python = options.installBasicRuntime
                                ? installUpscaleRuntime(*options.installBasicRuntime, cancel, stage).python : QString();
                        if (python.isEmpty())
                            pack::fail(tr("Wybierz Python z PyTorch, NumPy i Pillow."));
                        stage(UpscaleStage::DownloadingModels);
                        basicModelPath = checkBasicVsr(cancel, options.downloadBasicVsr);
                    } catch (const std::exception &error) {
                        pack::checkCancelled(&cancel);
                        basicError = QString::fromUtf8(error.what());
                    }
                }
                if (!basic && esrganBinary.isEmpty() && !esrganAttempted) {
                    esrganAttempted = true;
                    try {
                        if (options.installEsrgan) {
                            stage(UpscaleStage::DownloadingModels);
                            esrganBinary = installEsrgan(cancel);
                        }
                    } catch (const std::exception &error) {
                        esrganError = QString::fromUtf8(error.what());
                    }
                }
                if (basic && basicModelPath.isEmpty())
                    pack::fail(basicError);
                if (!basic && esrganBinary.isEmpty())
                    pack::fail(esrganError.isEmpty() ? tr("Zainstaluj Real-ESRGAN.") : esrganError);
                QTemporaryDir temp(cache.filePath("work-XXXXXX"));
                if (!temp.isValid())
                    pack::fail(tr("Nie można utworzyć folderu tymczasowego."));
                const auto intermediate = temp.filePath(input.video ? "out.mp4" : "out.png");
                stage(UpscaleStage::Processing);
                if (input.video)
                    upscaleVideo(ffmpeg, esrganBinary, basic ? python : QString(), basicModelPath,
                                 input.path, info, QDir(temp.path()), intermediate, cancel);
                else
                    upscaleImage(esrganBinary, input.path, QDir(temp.path()), intermediate, cancel);
                pack::checkCancelled(&cancel);
                if (!QFile::rename(intermediate, target) && QFileInfo(target).size() <= 0)
                    pack::fail(tr("Nie można zapisać poprawionych mediów."));
            }
            (input.video ? result.videos : result.images).insert(input.path, target);
        } catch (const std::exception &error) {
            if (cancel.load())
                break;
            ++result.failed;
            if (result.errors.size() < 5)
                result.errors << QFileInfo(input.path).fileName() + " — " + QString::fromUtf8(error.what()).left(1800);
        }
        progress(++done, int(files.size()));
    }
    result.cancelled = cancel.load();
    return result;
}
} // namespace studio
