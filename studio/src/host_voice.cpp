#include "host_voice.h"
#include "languages.h"
#include "media_tools.h"
#include "pack_builder.h"
#include "python_setup.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QUuid>

#ifdef Q_OS_WIN
#include <dxgi.h>
#endif

static void initializeHostVoiceResources() { Q_INIT_RESOURCE(studio_tts); }

namespace studio::hostVoice {
namespace {

QString H(const char *text) { return QCoreApplication::translate("HostVoice", text); }

bool writeFile(const QString &path, const QByteArray &bytes) {
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
}

QString copyBridge(const QTemporaryDir &temp) {
    initializeHostVoiceResources();
    const auto path = temp.filePath(QStringLiteral("host_voice_bridge.py"));
    QFile script(QStringLiteral(":/tts/host_voice_bridge.py"));
    return temp.isValid() && script.open(QIODevice::ReadOnly) && writeFile(path, script.readAll()) ? path : QString();
}

QString writeRequestJson(const QTemporaryDir &temp, const QJsonObject &obj,
                         const QString &name = QStringLiteral("request.json")) {
    const auto path = temp.filePath(name);
    return writeFile(path, QJsonDocument(obj).toJson(QJsonDocument::Compact)) ? path : QString();
}

struct ProcessResult {
    bool ok = false;
    bool cancelled = false;
    QByteArray stdoutData;
    QByteArray stderrData;
    QString error;
};

QProcessEnvironment bridgeEnvironment(const QString &toolkit, const QString &ffmpeg) {
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    env.insert(QStringLiteral("HF_HUB_DISABLE_TELEMETRY"), QStringLiteral("1"));
    if (env.contains(QStringLiteral("APPIMAGE")))
        env.remove(QStringLiteral("LD_LIBRARY_PATH"));
    QStringList extraPath;
    if (!ffmpeg.isEmpty()) {
        env.insert(QStringLiteral("FFMPEG"), ffmpeg);
        extraPath << QFileInfo(ffmpeg).absolutePath();
    } else if (!toolkit.isEmpty()) {
        const QDir bundled(QDir(toolkit).filePath(QStringLiteral("tools/ffmpeg/bin")));
        if (bundled.exists())
            extraPath << bundled.absolutePath();
    }
    if (!extraPath.isEmpty()) {
        const auto existing = env.value(QStringLiteral("PATH"));
        env.insert(QStringLiteral("PATH"), extraPath.join(QDir::listSeparator()) + QDir::listSeparator() + existing);
    }
    return env;
}

ProcessResult runBridgeProcess(const QString &program, const QStringList &arguments, const QString &workingDir,
                               const QProcessEnvironment &env, const std::atomic_bool *cancel,
                               const std::function<void(const QByteArray &)> &onLine = {},
                               bool mergeChannels = false) {
    ProcessResult out;
    if (program.isEmpty()) {
        out.error = H("Nie wybrano interpretera Python.");
        return out;
    }
    QProcess process;
    process.setProcessEnvironment(env);
    if (!workingDir.isEmpty())
        process.setWorkingDirectory(workingDir);
    if (mergeChannels)
        process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, arguments);
    if (!process.waitForStarted(5000)) {
        out.error = H("Nie można uruchomić procesu Python.") + QStringLiteral("\n") + process.errorString();
        return out;
    }
    QByteArray pending;
    const auto drain = [&] {
        const auto chunk = process.readAllStandardOutput();
        if (!chunk.isEmpty()) {
            out.stdoutData += chunk;
            if (onLine) {
                pending += chunk;
                for (qsizetype end; (end = pending.indexOf('\n')) >= 0;) {
                    const auto line = pending.left(end);
                    pending.remove(0, end + 1);
                    onLine(line);
                }
            }
        }
        if (!mergeChannels) {
            const auto errChunk = process.readAllStandardError();
            if (!errChunk.isEmpty())
                out.stderrData += errChunk;
        }
    };
    while (process.state() != QProcess::NotRunning) {
        if (cancel && cancel->load()) {
            out.cancelled = true;
            process.kill();
            process.waitForFinished(5000);
            break;
        }
        process.waitForReadyRead(100);
        drain();
    }
    drain();
    if (onLine && !pending.isEmpty())
        onLine(pending);
    out.ok = !out.cancelled && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    if (!out.ok && !out.cancelled) {
        const auto tail = QString::fromUtf8((out.stderrData.isEmpty() ? out.stdoutData : out.stderrData).right(3000)).trimmed();
        out.error = tail.isEmpty() ? H("Polecenie Python zakończyło się błędem (kod %1).").arg(process.exitCode()) : tail;
    }
    return out;
}

QJsonObject parseLastJsonLine(const QByteArray &stdoutData, QString *errorOut) {
    const auto lines = stdoutData.split('\n');
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        const auto trimmed = it->trimmed();
        if (!trimmed.startsWith('{'))
            continue;
        QJsonParseError err;
        const auto doc = QJsonDocument::fromJson(trimmed, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject())
            return doc.object();
    }
    if (errorOut)
        *errorOut = H("Nie udało się odczytać odpowiedzi z BuzzToolkit.");
    return {};
}

QString bridgeErrorPrefix(const QString &toolkit, const QString &python) {
    if (!isValidToolkitDir(toolkit))
        return H("Wybierz poprawny folder BuzzToolkit (zawierający plik buzz_voice.py).");
    if (python.isEmpty() || !QFileInfo(python).isExecutable())
        return H("Nie znaleziono działającego interpretera Python dla BuzzToolkit.");
    if (!isTrustedPair(toolkit, python))
        return QStringLiteral("BuzzToolkit / Python: confirm these paths in Host Voice first.");
    return {};
}

QString venvPythonIn(const QDir &envDir) {
#ifdef Q_OS_WIN
    return envDir.filePath(QStringLiteral("Scripts/python.exe"));
#else
    return envDir.filePath(QStringLiteral("bin/python"));
#endif
}

} // namespace

bool HostVoiceSettings::ready() const {
    return QFileInfo(reference).isFile() || (!modelDir.isEmpty() && QFileInfo(QDir(modelDir).filePath("reference.wav")).isFile());
}

QString packLanguageCode(const QString &language) {
    static const QMap<QString, QString> map{
        {"en", "GBR"}, {"es", "ESP"}, {"pt", "PRT"}, {"de", "DEU"}, {"fr", "FRA"}, {"it", "ITA"},
        {"nl", "NLD"}, {"ru", "RUS"}, {"pl", "POL"}, {"cs", "CZE"}, {"hr", "CRO"}, {"el", "GRC"},
        {"sv", "SWE"}, {"da", "DAN"}, {"no", "NOR"}, {"fi", "FIN"},
    };
    const auto base = languageCode(language).section('-', 0, 0);
    return map.value(base, base.isEmpty() ? QStringLiteral("GBR") : base.toUpper().left(3));
}

QString discLanguageCode(const QString &language) {
    const auto pack = packLanguageCode(language);
    return pack == QStringLiteral("GBR") ? QStringLiteral("INE") : pack;
}

bool isValidToolkitDir(const QString &dir) {
    if (dir.isEmpty())
        return false;
    const QDir d(dir);
    return QFileInfo(d.filePath(QStringLiteral("buzz_voice.py"))).isFile() &&
           QFileInfo(d.filePath(QStringLiteral("voice_trainer/run.py"))).isFile();
}

static QStringList pairPaths(const QString &toolkit, const QString &python) {
    const QFileInfo dir(toolkit), exe(python);
    if (!dir.isAbsolute() || !exe.isAbsolute() || !isValidToolkitDir(toolkit) ||
        !exe.isFile() || !exe.isExecutable() || dir.canonicalFilePath().isEmpty() ||
        exe.canonicalFilePath().isEmpty())
        return {};
    return {dir.canonicalFilePath(), exe.absoluteFilePath(), exe.canonicalFilePath()};
}

bool isTrustedPair(const QString &toolkit, const QString &python) {
    const auto paths = pairPaths(toolkit, python);
    return !paths.isEmpty() && QSettings().value("hostVoice/trustedPaths").toStringList() == paths;
}

bool trustPair(const QString &toolkit, const QString &python) {
    const auto paths = pairPaths(toolkit, python);
    if (paths.isEmpty()) return false;
    QSettings().setValue("hostVoice/trustedPaths", paths);
    return true;
}

QString defaultToolkitDir() {
    const auto saved = QSettings().value(QStringLiteral("hostVoice/toolkitDir")).toString();
    if (isValidToolkitDir(saved))
        return QDir::cleanPath(saved);

    QStringList roots;
    const auto addAncestors = [&](const QString &start) {
        QDir dir(start);
        for (int depth = 0; depth < 5; ++depth) {
            const auto abs = dir.absolutePath();
            if (!roots.contains(abs))
                roots << abs;
            if (!dir.cdUp())
                break;
        }
    };
    addAncestors(QCoreApplication::applicationDirPath());
    addAncestors(QDir::currentPath());

    for (const auto &rootPath : roots) {
        const QDir root(rootPath);
        if (isValidToolkitDir(rootPath))
            return QDir::cleanPath(rootPath);
        const auto direct = root.filePath(QStringLiteral("BuzzToolkit"));
        if (isValidToolkitDir(direct))
            return QDir::cleanPath(direct);
        const auto dirs = root.entryList({QStringLiteral("BuzzToolkit*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (const auto &sub : dirs) {
            const auto candidate1 = root.filePath(sub);
            if (isValidToolkitDir(candidate1))
                return QDir::cleanPath(candidate1);
            const auto candidate2 = QDir(candidate1).filePath(QStringLiteral("BuzzToolkit"));
            if (isValidToolkitDir(candidate2))
                return QDir::cleanPath(candidate2);
        }
    }
    return {};
}

QString toolkitDir() {
    const auto saved = QSettings().value(QStringLiteral("hostVoice/toolkitDir")).toString();
    if (!saved.isEmpty())
        return QDir::cleanPath(saved);
    return defaultToolkitDir();
}

void setToolkitDir(const QString &dir) {
    const auto cleaned = dir.trimmed().isEmpty() ? QString() : QDir::cleanPath(dir.trimmed());
    QSettings().setValue(QStringLiteral("hostVoice/toolkitDir"), cleaned);
}

GpuInfo detectGpu() {
    GpuInfo info;
    const auto smi = QStandardPaths::findExecutable(QStringLiteral("nvidia-smi"));
    if (!smi.isEmpty()) {
        QProcess proc;
        proc.start(smi, {QStringLiteral("--query-gpu=name"), QStringLiteral("--format=csv,noheader")});
        if (proc.waitForFinished(3000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
            const auto name = QString::fromUtf8(proc.readAllStandardOutput()).trimmed().split('\n').first().trimmed();
            if (!name.isEmpty()) {
                info.hasNvidia = true;
                info.summary = name;
            }
        }
    }
#ifdef Q_OS_WIN
    IDXGIFactory1 *factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        const auto release = qScopeGuard([factory] { factory->Release(); });
        QStringList amdNames;
        for (UINT index = 0;; ++index) {
            IDXGIAdapter1 *adapter = nullptr;
            if (FAILED(factory->EnumAdapters1(index, &adapter)))
                break;
            DXGI_ADAPTER_DESC1 desc{};
            const auto hr = adapter->GetDesc1(&desc);
            adapter->Release();
            if (SUCCEEDED(hr) && desc.VendorId == 0x1002 && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                const auto name = QString::fromWCharArray(desc.Description).trimmed();
                if (!name.isEmpty())
                    amdNames << name;
            }
        }
        if (!amdNames.isEmpty()) {
            info.hasAmd = true;
            // Prefer discrete Radeon RX/PRO over integrated "AMD Radeon(TM) Graphics" if both exist.
            QString best = amdNames.first();
            for (const auto &n : amdNames) {
                if (n.contains(QStringLiteral("RX "), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("PRO "), Qt::CaseInsensitive)) {
                    best = n;
                    if (n.contains(QStringLiteral("7")) || n.contains(QStringLiteral("9")) || n.contains(QStringLiteral("6")))
                        break;
                }
            }
            if (!info.hasNvidia)
                info.summary = best;
        }
    }
#elif defined(Q_OS_LINUX)
    if (QFileInfo::exists(QStringLiteral("/dev/kfd"))) {
        info.hasAmd = true;
        if (!info.hasNvidia)
            info.summary = QStringLiteral("AMD ROCm");
    }
#endif
    if (info.summary.isEmpty())
        info.summary = QStringLiteral("CPU");
    return info;
}

QString detectedVenvPython(const QString &toolkit) {
    const auto rootPath = toolkit.isEmpty() ? toolkitDir() : toolkit;
    if (rootPath.isEmpty())
        return {};
    const QDir toolsDir(QDir(rootPath).filePath(QStringLiteral("tools")));
    const auto gpu = detectGpu();
    const auto amdPy = venvPythonIn(QDir(toolsDir.filePath(QStringLiteral("clone_venv_amd"))));
    const auto stdPy = venvPythonIn(QDir(toolsDir.filePath(QStringLiteral("clone_venv"))));
    if (gpu.hasAmd && !gpu.hasNvidia && QFileInfo(amdPy).isExecutable())
        return QDir::cleanPath(amdPy);
    if (QFileInfo(stdPy).isExecutable())
        return QDir::cleanPath(stdPy);
    if (QFileInfo(amdPy).isExecutable())
        return QDir::cleanPath(amdPy);
    return {};
}

QString configuredPython(const QString &toolkit) {
    const auto custom = QSettings().value(QStringLiteral("hostVoice/python")).toString();
    if (!custom.isEmpty() && QFileInfo(custom).isExecutable())
        return QDir::cleanPath(custom);
    return detectedVenvPython(toolkit);
}

void setConfiguredPython(const QString &path) {
    const auto cleaned = path.trimmed().isEmpty() ? QString() : QDir::cleanPath(path.trimmed());
    QSettings().setValue(QStringLiteral("hostVoice/python"), cleaned);
}

QString anyPython(const QString &toolkit) {
    const auto envPy = configuredPython(toolkit);
    if (!envPy.isEmpty())
        return envPy;
    const auto tk = toolkit.isEmpty() ? toolkitDir() : toolkit;
    if (!tk.isEmpty()) {
        const auto toolsVenv = venvPythonIn(QDir(QDir(tk).filePath(QStringLiteral("tools/venv"))));
        if (QFileInfo(toolsVenv).isExecutable())
            return toolsVenv;
    }
    for (const auto *name : {"python", "python3"}) {
        const auto exe = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!exe.isEmpty())
            return exe;
    }
    return {};
}

HostVoiceSettings savedProfile(const QString &language) {
    const auto code = languageCode(language);
    if (code.isEmpty())
        return {};
    const auto m = QSettings().value(QStringLiteral("hostVoice/profiles/") + code).toMap();
    HostVoiceSettings s;
    s.modelId = m.value(QStringLiteral("modelId")).toString();
    s.modelDir = m.value(QStringLiteral("modelDir")).toString();
    s.reference = m.value(QStringLiteral("reference")).toString();
    s.workDir = m.value(QStringLiteral("workDir")).toString();
    s.device = m.value(QStringLiteral("device"), QStringLiteral("auto")).toString();
    s.verify = m.value(QStringLiteral("verify"), true).toBool();
    s.master = m.value(QStringLiteral("master"), true).toBool();
    s.noMiopen = m.value(QStringLiteral("noMiopen"), false).toBool();
    s.exaggeration = std::clamp(m.value(QStringLiteral("exaggeration"), 0.5).toDouble(), 0.25, 2.0);
    s.cfg = std::clamp(m.value(QStringLiteral("cfg"), 0.5).toDouble(), 0.0, 1.0);
    s.temperature = std::clamp(m.value(QStringLiteral("temperature"), 0.8).toDouble(), 0.05, 2.0);
    return s;
}

void saveProfile(const QString &language, const HostVoiceSettings &settings) {
    const auto code = languageCode(language);
    if (code.isEmpty())
        return;
    QVariantMap m{
        {QStringLiteral("modelId"), settings.modelId},
        {QStringLiteral("modelDir"), settings.modelDir},
        {QStringLiteral("reference"), settings.reference},
        {QStringLiteral("workDir"), settings.workDir},
        {QStringLiteral("device"), settings.device.isEmpty() ? QStringLiteral("auto") : settings.device},
        {QStringLiteral("verify"), settings.verify},
        {QStringLiteral("master"), settings.master},
        {QStringLiteral("noMiopen"), settings.noMiopen},
        {QStringLiteral("exaggeration"), settings.exaggeration},
        {QStringLiteral("cfg"), settings.cfg},
        {QStringLiteral("temperature"), settings.temperature},
    };
    QSettings().setValue(QStringLiteral("hostVoice/profiles/") + code, m);
}

QString defaultTrainingWorkDir(const QString &language, const QString &modelWorkDir) {
    const auto saved = savedProfile(language).workDir;
    if (!saved.isEmpty())
        return QDir::cleanPath(saved);
    if (!modelWorkDir.isEmpty() && QDir(modelWorkDir).exists())
        return QDir::cleanPath(modelWorkDir);
    const auto base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (base.isEmpty())
        return {};
    return QDir::cleanPath(QDir(base).filePath(QStringLiteral("host-voice-training/") + packLanguageCode(language)));
}

static bool isValidDiscDir(const QString &disc) {
    return !disc.isEmpty() && QFileInfo(QDir(disc).filePath(QStringLiteral("PS3_GAME/PARAM.SFO"))).isFile();
}

QString defaultDiscDir(const QString &language) {
    const auto game = gameDirectory();
    if (!game.isEmpty()) {
        const auto disc = QDir(QDir(game).filePath(QStringLiteral("runtime"))).filePath(QStringLiteral("disc"));
        if (isValidDiscDir(disc))
            return QDir::cleanPath(disc);
    }
    const auto saved = QSettings().value(QStringLiteral("hostVoice/discDir")).toString();
    if (isValidDiscDir(saved))
        return QDir::cleanPath(saved);
    const auto runtime = suggestBuildSettings(languageCode(language)).value(QStringLiteral("runtimeRoot")).toString();
    if (!runtime.isEmpty()) {
        const auto disc = QDir(runtime).filePath(QStringLiteral("disc"));
        if (isValidDiscDir(disc))
            return QDir::cleanPath(disc);
    }
    QStringList roots;
    const auto addAncestors = [&](const QString &start) {
        QDir dir(start);
        for (int depth = 0; depth < 5; ++depth) {
            const auto abs = dir.absolutePath();
            if (!roots.contains(abs))
                roots << abs;
            if (!dir.cdUp())
                break;
        }
    };
    addAncestors(QCoreApplication::applicationDirPath());
    addAncestors(QDir::currentPath());
    for (const auto &rootPath : roots) {
        const QDir root(rootPath);
        for (const auto &rel : {QStringLiteral("disc"), QStringLiteral("runtime/disc"),
                                QStringLiteral("game/runtime/disc"), QStringLiteral("BuzzPrepare/game/runtime/disc")}) {
            const auto candidate = root.filePath(rel);
            if (isValidDiscDir(candidate))
                return QDir::cleanPath(candidate);
        }
        const auto dirs = root.entryList({QStringLiteral("BuzzPrepare*")}, QDir::Dirs | QDir::NoDotAndDotDot,
                                         QDir::Name | QDir::Reversed);
        for (const auto &sub : dirs) {
            const auto c1 = QDir(root.filePath(sub)).filePath(QStringLiteral("game/runtime/disc"));
            if (isValidDiscDir(c1))
                return QDir::cleanPath(c1);
            const auto c2 = QDir(root.filePath(sub)).filePath(QStringLiteral("BuzzPrepare/game/runtime/disc"));
            if (isValidDiscDir(c2))
                return QDir::cleanPath(c2);
        }
    }
    return {};
}

void setSavedDiscDir(const QString &dir) {
    const auto cleaned = dir.trimmed().isEmpty() ? QString() : QDir::cleanPath(dir.trimmed());
    QSettings().setValue(QStringLiteral("hostVoice/discDir"), cleaned);
}

LanguageCatalog listVoices(const QString &toolkit, const QString &language) {
    LanguageCatalog cat;
    const auto python = anyPython(toolkit);
    if (const auto err = bridgeErrorPrefix(toolkit, python); !err.isEmpty()) {
        cat.error = err;
        return cat;
    }
    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    if (bridge.isEmpty()) {
        cat.error = H("Nie można przygotować skryptu pomocniczego BuzzToolkit.");
        return cat;
    }
    const auto res = runBridgeProcess(
        python, {QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), bridge, QStringLiteral("--toolkit"), toolkit,
                 QStringLiteral("list-voices"), QStringLiteral("--lang"), languageCode(language).isEmpty() ? language : languageCode(language)},
        toolkit, bridgeEnvironment(toolkit, {}), nullptr);
    if (!res.ok) {
        cat.error = res.error;
        return cat;
    }
    const auto obj = parseLastJsonLine(res.stdoutData, &cat.error);
    if (!cat.error.isEmpty())
        return cat;
    cat.lang = obj.value(QStringLiteral("lang")).toString();
    cat.iso = obj.value(QStringLiteral("iso")).toString();
    cat.discLang = obj.value(QStringLiteral("discLang")).toString();
    cat.pronunciationPath = obj.value(QStringLiteral("pronunciationPath")).toString();
    cat.pronunciationExists = obj.value(QStringLiteral("pronunciationExists")).toBool();
    for (const auto &v : obj.value(QStringLiteral("voices")).toArray()) {
        const auto m = v.toObject();
        VoiceEntry e;
        e.id = m.value(QStringLiteral("id")).toString();
        e.name = m.value(QStringLiteral("name")).toString();
        e.lang = m.value(QStringLiteral("lang")).toString();
        e.iso = m.value(QStringLiteral("iso")).toString();
        e.modelDir = m.value(QStringLiteral("modelDir")).toString();
        e.reference = m.value(QStringLiteral("reference")).toString();
        e.workDir = m.value(QStringLiteral("workDir")).toString();
        e.reportPath = m.value(QStringLiteral("reportPath")).toString();
        e.trained = m.value(QStringLiteral("trained")).toBool();
        e.hasLora = m.value(QStringLiteral("hasLora")).toBool();
        e.hasReport = m.value(QStringLiteral("hasReport")).toBool();
        e.s3genSteps = m.value(QStringLiteral("s3genSteps")).toInt();
        e.t3Steps = m.value(QStringLiteral("t3Steps")).toInt();
        cat.voices << std::move(e);
    }
    return cat;
}

PronunciationPreview previewPronunciation(const QString &toolkit, const QString &language, const QString &text,
                                          const QJsonObject &pronounce, const QString &say) {
    PronunciationPreview out;
    const auto python = anyPython(toolkit);
    if (const auto err = bridgeErrorPrefix(toolkit, python); !err.isEmpty()) {
        out.error = err;
        return out;
    }
    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    const auto req = writeRequestJson(temp, QJsonObject{
        {QStringLiteral("text"), text},
        {QStringLiteral("lang"), languageCode(language).isEmpty() ? language : languageCode(language)},
        {QStringLiteral("pronounce"), pronounce},
        {QStringLiteral("say"), say},
    });
    if (bridge.isEmpty() || req.isEmpty()) {
        out.error = H("Nie można przygotować zapytania wymowy.");
        return out;
    }
    const auto res = runBridgeProcess(
        python, {QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), bridge, QStringLiteral("--toolkit"), toolkit,
                 QStringLiteral("preview"), QStringLiteral("--input"), req},
        toolkit, bridgeEnvironment(toolkit, {}), nullptr);
    if (!res.ok) {
        out.error = res.error;
        return out;
    }
    const auto obj = parseLastJsonLine(res.stdoutData, &out.error);
    if (!out.error.isEmpty())
        return out;
    out.spoken = obj.value(QStringLiteral("spoken")).toString();
    out.prepared = obj.value(QStringLiteral("prepared")).toString();
    out.numbers = obj.value(QStringLiteral("numbers")).toString();
    out.lang = obj.value(QStringLiteral("lang")).toString();
    out.iso = obj.value(QStringLiteral("iso")).toString();
    out.ttsTag = obj.value(QStringLiteral("ttsTag")).toString();
    for (const auto &v : obj.value(QStringLiteral("unmatched")).toArray())
        out.unmatched << v.toString();
    for (const auto &v : obj.value(QStringLiteral("problems")).toArray())
        out.problems << v.toString();
    return out;
}

static PronunciationFile runPronFileOp(const QString &toolkit, const QString &language, const QString &op,
                                       const QString &text = {}) {
    PronunciationFile out;
    const auto python = anyPython(toolkit);
    if (const auto err = bridgeErrorPrefix(toolkit, python); !err.isEmpty()) {
        out.error = err;
        return out;
    }
    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    QString req;
    if (op == QStringLiteral("save"))
        req = writeRequestJson(temp, QJsonObject{{QStringLiteral("text"), text}});
    if (bridge.isEmpty() || (op == QStringLiteral("save") && req.isEmpty())) {
        out.error = H("Nie można przygotować pliku wymowy.");
        return out;
    }
    QStringList args{QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), bridge, QStringLiteral("--toolkit"), toolkit,
                     QStringLiteral("pron-file"), QStringLiteral("--lang"), languageCode(language).isEmpty() ? language : languageCode(language),
                     QStringLiteral("--op"), op};
    if (!req.isEmpty())
        args << QStringLiteral("--input") << req;
    const auto res = runBridgeProcess(python, args, toolkit, bridgeEnvironment(toolkit, {}), nullptr);
    if (!res.ok) {
        out.error = res.error;
        return out;
    }
    const auto obj = parseLastJsonLine(res.stdoutData, &out.error);
    if (!out.error.isEmpty())
        return out;
    out.path = obj.value(QStringLiteral("path")).toString();
    out.lang = obj.value(QStringLiteral("lang")).toString();
    out.iso = obj.value(QStringLiteral("iso")).toString();
    out.text = obj.value(QStringLiteral("text")).toString();
    out.numbers = obj.value(QStringLiteral("numbers")).toString();
    out.count = obj.value(QStringLiteral("count")).toInt();
    for (const auto &v : obj.value(QStringLiteral("problems")).toArray())
        out.problems << v.toString();
    return out;
}

PronunciationFile loadPronunciationFile(const QString &toolkit, const QString &language) {
    return runPronFileOp(toolkit, language, QStringLiteral("get"));
}

PronunciationFile savePronunciationFile(const QString &toolkit, const QString &language, const QString &text) {
    return runPronFileOp(toolkit, language, QStringLiteral("save"), text);
}

HostVoiceBatch generateSpeech(const QString &toolkit, const QString &python, const QString &ffmpeg,
                              const QString &language, const HostVoiceSettings &settings,
                              const QVector<HostVoiceJob> &jobs, const std::atomic_bool *cancel,
                              const std::function<void(int, int)> &progress) {
    HostVoiceBatch result;
    if (jobs.isEmpty())
        return result;
    if (const auto err = bridgeErrorPrefix(toolkit, python); !err.isEmpty()) {
        result.errors << err;
        return result;
    }
    auto reference = settings.reference;
    if (reference.isEmpty() && !settings.modelDir.isEmpty())
        reference = QDir(settings.modelDir).filePath(QStringLiteral("reference.wav"));
    if (!QFileInfo(reference).isFile()) {
        result.errors << H("Wybierz wytrenowany model głosu lub plik referencyjny WAV.");
        return result;
    }

    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    if (bridge.isEmpty()) {
        result.errors << H("Nie można przygotować skryptu pomocniczego BuzzToolkit.");
        return result;
    }

    QJsonArray jobArray;
    for (const auto &job : jobs) {
        jobArray.append(QJsonObject{
            {QStringLiteral("text"), job.text},
            {QStringLiteral("say"), job.say},
            {QStringLiteral("pronounce"), job.pronounce},
            {QStringLiteral("destination"), job.destination},
        });
    }
    const auto req = writeRequestJson(temp, QJsonObject{
        {QStringLiteral("language"), languageCode(language).isEmpty() ? language : languageCode(language)},
        {QStringLiteral("modelDir"), settings.modelDir},
        {QStringLiteral("reference"), reference},
        {QStringLiteral("verify"), settings.verify},
        {QStringLiteral("master"), settings.master},
        {QStringLiteral("device"), settings.device.isEmpty() ? QStringLiteral("auto") : settings.device},
        {QStringLiteral("noMiopen"), settings.noMiopen},
        {QStringLiteral("exaggeration"), settings.exaggeration},
        {QStringLiteral("cfg"), settings.cfg},
        {QStringLiteral("temperature"), settings.temperature},
        {QStringLiteral("seed"), settings.seed},
        {QStringLiteral("keepTakes"), settings.keepTakes},
        {QStringLiteral("jobs"), jobArray},
    });
    if (req.isEmpty()) {
        result.errors << H("Nie można zapisać manifestu generowania mowy.");
        return result;
    }

    QStringList args{QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), QStringLiteral("-u"), bridge,
                     QStringLiteral("--toolkit"), toolkit};
    if (!ffmpeg.isEmpty())
        args << QStringLiteral("--ffmpeg") << ffmpeg;
    args << QStringLiteral("generate") << QStringLiteral("--input") << req;

    int completed = 0;
    const auto proc = runBridgeProcess(
        python, args, toolkit, bridgeEnvironment(toolkit, ffmpeg), cancel,
        [&](const QByteArray &line) {
            const auto trimmed = line.trimmed();
            if (trimmed.startsWith("buzz-host-voice-device:")) {
                result.deviceUsed = QString::fromUtf8(trimmed.mid(23));
            } else if (trimmed.startsWith("buzz-host-voice-takes:")) {
                const auto obj = QJsonDocument::fromJson(trimmed.mid(22)).object();
                QVector<HostVoiceTake> list;
                for (const auto &v : obj.value(QStringLiteral("takes")).toArray()) {
                    const auto t = v.toObject();
                    list.append({t.value(QStringLiteral("path")).toString(), t.value(QStringLiteral("heard")).toString(),
                                 t.value(QStringLiteral("wer")).toDouble(-1), t.value(QStringLiteral("best")).toBool()});
                }
                result.takes.insert(obj.value(QStringLiteral("index")).toInt(), list);
            } else if (trimmed.startsWith("buzz-host-voice:")) {
                bool ok = false;
                const int idx = trimmed.mid(16).toInt(&ok);
                if (ok && idx >= 0) {
                    ++completed;
                    if (progress)
                        progress(completed, int(jobs.size()));
                }
            }
        });
    result.cancelled = proc.cancelled;
    for (qsizetype i = 0; i < jobs.size(); ++i) {
        QFile wave(jobs[i].destination);
        if (!wave.open(QIODevice::ReadOnly) || wave.size() <= 44)
            continue;
        const auto head = wave.read(12);
        if (head.startsWith("RIFF") && head.mid(8, 4) == "WAVE")
            result.written << i;
    }
    if (!result.cancelled && result.written.size() != jobs.size()) {
        result.errors << H("BuzzToolkit nie wygenerował wszystkich nagrań. Sprawdź środowisko Python i logi.");
        if (!proc.error.isEmpty())
            result.errors << proc.error;
    }
    return result;
}

SayResult testWord(const QString &toolkit, const QString &python, const QString &ffmpeg, const QString &language,
                   const HostVoiceSettings &settings, const QString &text, int takes, bool includeReal,
                   bool showOnly, const std::atomic_bool *cancel) {
    SayResult out;
    const auto py = showOnly ? anyPython(toolkit) : python;
    if (const auto err = bridgeErrorPrefix(toolkit, py); !err.isEmpty()) {
        out.error = err;
        return out;
    }
    auto reference = settings.reference;
    if (reference.isEmpty() && !settings.modelDir.isEmpty())
        reference = QDir(settings.modelDir).filePath(QStringLiteral("reference.wav"));
    if (!showOnly && !QFileInfo(reference).isFile()) {
        out.error = H("Wybierz wytrenowany model głosu lub plik referencyjny WAV.");
        return out;
    }
    const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const auto outDir = QDir(QDir(cacheRoot).filePath(QStringLiteral("host-voice-say")))
                            .filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));

    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    const auto req = writeRequestJson(temp, QJsonObject{
        {QStringLiteral("text"), text},
        {QStringLiteral("lang"), languageCode(language).isEmpty() ? language : languageCode(language)},
        {QStringLiteral("modelDir"), settings.modelDir},
        {QStringLiteral("reference"), reference},
        {QStringLiteral("workDir"), settings.workDir},
        {QStringLiteral("takes"), std::clamp(takes, 1, 6)},
        {QStringLiteral("exaggeration"), settings.exaggeration},
        {QStringLiteral("cfg"), settings.cfg},
        {QStringLiteral("temperature"), settings.temperature},
        {QStringLiteral("includeReal"), includeReal},
        {QStringLiteral("showOnly"), showOnly},
        {QStringLiteral("outDir"), outDir},
        {QStringLiteral("device"), settings.device.isEmpty() ? QStringLiteral("auto") : settings.device},
        {QStringLiteral("noMiopen"), settings.noMiopen},
        {QStringLiteral("master"), settings.master},
    });
    if (bridge.isEmpty() || req.isEmpty()) {
        out.error = H("Nie można przygotować testu słowa.");
        return out;
    }
    QStringList args{QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), bridge,
                     QStringLiteral("--toolkit"), toolkit};
    if (!ffmpeg.isEmpty())
        args << QStringLiteral("--ffmpeg") << ffmpeg;
    args << QStringLiteral("say") << QStringLiteral("--input") << req;

    const auto proc = runBridgeProcess(py, args, toolkit, bridgeEnvironment(toolkit, ffmpeg), cancel);
    if (proc.cancelled) {
        out.error = H("Anulowano.");
        return out;
    }
    if (!proc.ok) {
        out.error = proc.error;
        return out;
    }
    const auto obj = parseLastJsonLine(proc.stdoutData, &out.error);
    if (!out.error.isEmpty())
        return out;
    out.text = obj.value(QStringLiteral("text")).toString();
    out.prepared = obj.value(QStringLiteral("prepared")).toString();
    out.ttsTag = obj.value(QStringLiteral("ttsTag")).toString();
    for (const auto &v : obj.value(QStringLiteral("problems")).toArray())
        out.problems << v.toString();
    for (const auto &v : obj.value(QStringLiteral("takes")).toArray())
        out.takes << v.toString();
    for (const auto &v : obj.value(QStringLiteral("realClips")).toArray()) {
        const auto m = v.toObject();
        out.realClips.append({m.value(QStringLiteral("path")).toString(), m.value(QStringLiteral("text")).toString()});
    }
    return out;
}

ReportResult buildReport(const QString &toolkit, const QString &language, const QString &modelDir,
                         const QString &workDir, const QJsonArray &studioLines) {
    ReportResult out;
    const auto python = anyPython(toolkit);
    if (const auto err = bridgeErrorPrefix(toolkit, python); !err.isEmpty()) {
        out.error = err;
        return out;
    }
    if (modelDir.isEmpty() || !QFileInfo(QDir(modelDir).filePath(QStringLiteral("info.json"))).isFile()) {
        out.error = H("Wybierz wytrenowany model głosu (z plikiem info.json), aby wygenerować raport.");
        return out;
    }
    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    const auto req = writeRequestJson(temp, QJsonObject{
        {QStringLiteral("modelDir"), modelDir},
        {QStringLiteral("workDir"), workDir},
        {QStringLiteral("lang"), languageCode(language).isEmpty() ? language : languageCode(language)},
        {QStringLiteral("studioLines"), studioLines},
    });
    if (bridge.isEmpty() || req.isEmpty()) {
        out.error = H("Nie można przygotować raportu głosu.");
        return out;
    }
    const auto proc = runBridgeProcess(
        python, {QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), bridge,
                 QStringLiteral("--toolkit"), toolkit, QStringLiteral("report"), QStringLiteral("--input"), req},
        toolkit, bridgeEnvironment(toolkit, {}), nullptr);
    if (!proc.ok) {
        out.error = proc.error;
        return out;
    }
    const auto obj = parseLastJsonLine(proc.stdoutData, &out.error);
    if (!out.error.isEmpty())
        return out;
    out.path = obj.value(QStringLiteral("path")).toString();
    out.text = obj.value(QStringLiteral("text")).toString();
    return out;
}

SpeechResult runTraining(const TrainOptions &options, const std::atomic_bool &cancel,
                         const std::function<void(const QString &)> &onOutput) {
    if (const auto err = bridgeErrorPrefix(options.toolkitDir, options.python); !err.isEmpty())
        return {{}, err};
    if (options.discDir.isEmpty() || !QDir(options.discDir).exists())
        return {{}, H("Wybierz folder rozpakowanej płyty gry (zawierający PS3_GAME).")};
    if (options.workDir.isEmpty())
        return {{}, H("Wybierz folder roboczy treningu głosu.")};
    if (options.modelName.trimmed().isEmpty())
        return {{}, H("Podaj nazwę modelu głosu.")};

    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    const auto req = writeRequestJson(temp, QJsonObject{
        {QStringLiteral("discDir"), options.discDir},
        {QStringLiteral("workDir"), options.workDir},
        {QStringLiteral("modelName"), options.modelName.trimmed()},
        {QStringLiteral("lang"), languageCode(options.lang).isEmpty() ? options.lang : languageCode(options.lang)},
        {QStringLiteral("preset"), options.preset == QStringLiteral("best") ? QStringLiteral("best") : QStringLiteral("standard")},
        {QStringLiteral("device"), options.device.isEmpty() ? QStringLiteral("auto") : options.device},
        {QStringLiteral("packs"), QJsonArray::fromStringList(options.packs)},
        {QStringLiteral("studioLines"), options.studioLines},
        {QStringLiteral("preview"), options.preview},
        {QStringLiteral("retext"), options.retext},
        {QStringLiteral("retrainS3gen"), options.retrainS3gen},
        {QStringLiteral("retrainT3"), options.retrainT3},
        {QStringLiteral("noMiopen"), options.noMiopen},
    });
    if (bridge.isEmpty() || req.isEmpty())
        return {{}, H("Nie można uruchomić treningu głosu.")};

    QStringList args{QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), QStringLiteral("-u"), bridge,
                     QStringLiteral("--toolkit"), options.toolkitDir};
    if (!options.ffmpeg.isEmpty())
        args << QStringLiteral("--ffmpeg") << options.ffmpeg;
    args << QStringLiteral("train") << QStringLiteral("--input") << req;

    const auto proc = runBridgeProcess(
        options.python, args, options.toolkitDir, bridgeEnvironment(options.toolkitDir, options.ffmpeg), &cancel,
        [&](const QByteArray &line) {
            if (onOutput)
                onOutput(QString::fromUtf8(line));
        },
        true);
    if (proc.cancelled)
        return {{}, H("Anulowano trening głosu.")};
    if (!proc.ok)
        return {{}, proc.error};
    return {QDir(options.toolkitDir).filePath(QStringLiteral("voice_models/") + options.modelName.trimmed()), {}};
}

SpeechResult runGpuCheck(const QString &toolkit, const QString &python, const QString &device, bool noMiopen,
                         const std::atomic_bool &cancel, const std::function<void(const QString &)> &onOutput) {
    if (const auto err = bridgeErrorPrefix(toolkit, python); !err.isEmpty())
        return {{}, err};
    const QTemporaryDir temp;
    const auto bridge = copyBridge(temp);
    if (bridge.isEmpty())
        return {{}, H("Nie można przygotować testu GPU.")};
    QStringList args{QStringLiteral("-I"), QStringLiteral("-X"), QStringLiteral("utf8"), QStringLiteral("-u"), bridge,
                     QStringLiteral("--toolkit"), toolkit, QStringLiteral("gpu-check"),
                     QStringLiteral("--device"), device.isEmpty() ? QStringLiteral("auto") : device};
    if (noMiopen)
        args << QStringLiteral("--no-miopen");
    if (device == QStringLiteral("cpu"))
        args << QStringLiteral("--cpu");

    const auto proc = runBridgeProcess(
        python, args, toolkit, bridgeEnvironment(toolkit, {}), &cancel,
        [&](const QByteArray &line) {
            if (onOutput)
                onOutput(QString::fromUtf8(line));
        },
        true);
    if (proc.cancelled)
        return {{}, H("Anulowano test GPU.")};
    if (!proc.ok)
        return {{}, proc.error};
    return {python, {}};
}

SpeechResult setupAmdRuntime(const QString &toolkit, const std::atomic_bool &cancel,
                             const std::function<void(const QString &)> &onOutput) {
#ifdef Q_OS_WIN
    if (!isValidToolkitDir(toolkit))
        return {{}, H("Wybierz poprawny folder BuzzToolkit (zawierający plik buzz_voice.py).")};
    const auto script = QDir(toolkit).filePath(QStringLiteral("tools/setup_amd.ps1"));
    if (!QFileInfo(script).isFile())
        return {{}, H("W folderze BuzzToolkit brakuje skryptu tools/setup_amd.ps1.")};
    const auto ps = QStandardPaths::findExecutable(QStringLiteral("powershell.exe"));
    if (ps.isEmpty())
        return {{}, H("Nie znaleziono powershell.exe.")};
    const auto proc = runBridgeProcess(
        ps,
        {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
         QStringLiteral("-File"), QDir::toNativeSeparators(script)},
        toolkit, bridgeEnvironment(toolkit, {}), &cancel,
        [&](const QByteArray &line) {
            if (onOutput)
                onOutput(QString::fromUtf8(line));
        },
        true);
    if (proc.cancelled)
        return {{}, H("Anulowano konfigurację AMD ROCm.")};
    const auto amdPy = venvPythonIn(QDir(QDir(toolkit).filePath(QStringLiteral("tools/clone_venv_amd"))));
    if (!proc.ok)
        return {{}, proc.error};
    if (!QFileInfo(amdPy).isExecutable())
        return {{}, H("Skrypt zakończył się bez utworzenia środowiska clone_venv_amd.")};
    setConfiguredPython(amdPy);
    return {QDir::cleanPath(amdPy), {}};
#else
    Q_UNUSED(toolkit);
    Q_UNUSED(cancel);
    Q_UNUSED(onOutput);
    return {{}, H("Automatyczna konfiguracja ROCm przez setup_amd.ps1 jest dostępna w systemie Windows.")};
#endif
}

} // namespace studio::hostVoice
