#include "controller.h"
#include "omnivoice.h"
#include "mods.h"
#include "localization.h"
#include "main_window.h"
#include <QFile>
#include <QApplication>
#include <QCoreApplication>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLibraryInfo>
#include <QLocale>
#include <QTimer>
#include <QTranslator>
#include <cstdio>

static QString uiLanguageOverride(const QStringList &args) {
    const int index = args.indexOf("--ui-language");
    return index < 0 ? QString() : args.value(index + 1);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        const QByteArray mode(argv[i]);
        if ((mode == "--install-omnivoice" || mode == "--build" || mode == "--install-pack" || mode == "--mods") && i + 1 < argc) {
            // QImageReader's SVG plugin needs a font database, including in CLI builds.
#ifndef Q_OS_WIN
            if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
                qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
                qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
            QGuiApplication app(argc, argv);
            app.setOrganizationName("BuzzRecomp");
            app.setApplicationName("QuestionStudio");
            const auto args = app.arguments();
            Localization localization(nullptr, uiLanguageOverride(args));
            auto option = [&](const QString &key, const QString &fallback = QString()) {
                const int at = args.indexOf(key);
                return at >= 0 && at + 1 < args.size() ? args[at + 1] : fallback;
            };
            if (mode == "--install-omnivoice") {
                const auto result = studio::installOmniVoice(args[i+1], std::atomic_bool(false), [](int) {});
                const QJsonObject response{{"ok", result.ok()}, {"error", result.error}, {"python", result.path},
                                           {"backend", studio::managedOmniVoiceBackend()}};
                const auto data = QJsonDocument(response).toJson();
                std::fwrite(data.constData(), 1, size_t(data.size()), stdout);
                return result.ok() ? 0 : 1;
            }
            if (mode == "--mods") {
                QJsonObject response;
                const auto action = args[i+1], root = option("--runtime"), path = option("--file");
                try {
                    if (action == "export-classic") studio::mods::exportClassic(path);
                    else if (action == "tool" || action == "build-resources") {
                        if (action == "build-resources" && path.isEmpty()) throw std::runtime_error("missing --file");
                        const auto inputs = option("--inputs");
                        const auto form = QJsonDocument::fromJson(inputs.toUtf8());
                        if (!inputs.isEmpty() && !form.isObject()) throw std::runtime_error("expected JSON object for --inputs");
                        response["tool"] = studio::mods::tool(root, option("--id"), form.object(),
                            action=="tool" ? QString() : path);
                    }
                    else if (action == "split") response["path"] = studio::mods::split(path, option("--out"), option("--language"));
                    else {
                        if (action == "update-official") response["updated"] = studio::mods::updateOfficial(root);
                        else if (action == "classic") studio::mods::installClassic(root);
                        else if (action == "globe-audio") response["imported"] = studio::mods::installGlobeAudio(root, path);
                        else if (action == "install") studio::mods::install(root, path);
                        else if (action == "rollback-resources") studio::mods::rollbackResources(root,option("--id"));
                        else if (action == "uninstall") studio::mods::uninstall(root, option("--id"));
                        else if (action == "enable" || action == "disable") studio::mods::enable(root, option("--id"), action=="enable");
                        else if (action != "list") throw std::runtime_error("unknown mod command");
                        if (action != "update-official") response["mods"] = studio::mods::list(root);
                    }
                    response["ok"] = true;
                } catch (const std::exception &e) { response["error"] = QString::fromUtf8(e.what()); }
                const auto data = QJsonDocument(response).toJson();
                std::fwrite(data.constData(), 1, size_t(data.size()), stdout);
                return response["ok"].toBool() ? 0 : 1;
            }
            studio::BuildResult result;
            if (mode == "--install-pack")
                result =
                    studio::installPack(args[i + 1], option("--runtime"), option("--title-id", "BCES00647"), {}, nullptr, true, args.contains("--with-mods"));
            else {
                const auto loaded = studio::loadDocument(args[i + 1], option("--language"));
                if (!loaded.ok())
                    result.error = loaded.error;
                else {
                    studio::BuildRequest request;
                    request.document = loaded.document;
                    request.templatePath = option("--template");
                    request.outputDirectory = option("--out");
                    request.ffmpeg = option("--ffmpeg", studio::defaultFfmpeg());
                    request.number =
                        option("--pack", QString::number(loaded.document.packExtra["number"].toInt(103)))
                            .toInt();
                    const auto savedBase = loaded.document.packExtra["category_base"];
                    request.automaticCategoryBase = !args.contains("--category-base") && !savedBase.isDouble();
                    request.categoryBase = option("--category-base", QString::number(savedBase.toInt())).toInt();
                    request.runtimeRoot = option("--runtime");
                    request.addTuneWarp = args.contains("--add-tune-warp");
                    request.includeClassicMedia = args.contains("--classic-round-media");
                    request.introVoice = option("--intro-voice");
                    request.narrateMissing = args.contains("--narrate-missing");
                    request.classicSource = option("--classic-source");
                    request.splitMods = args.contains("--split-mods");
                    request.modIds = option("--addons").split(',', Qt::SkipEmptyParts);
                    request.quizTvSource = option("--quiztv");
                    request.includeQuizTvRoundMedia = args.contains("--quiztv-round-media");
                    request.titleId = option("--title-id", "BCES00647");
                    request.savePkg = args.contains("--pkg");
                    request.nativePkg = !args.contains("--keep-mod-rounds");
                    request.install = args.contains("--install");
                    result = studio::buildPack(request);
                }
            }
            auto map = result.map();
            map["ok"] = result.ok();
            const auto bytes = QJsonDocument::fromVariant(map).toJson();
            std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
            return result.ok() ? 0 : 1;
        }
    }
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]) == "--inspect" && i + 1 < argc) {
            QCoreApplication app(argc, argv);
            app.setOrganizationName("BuzzRecomp");
            app.setApplicationName("QuestionStudio");
            const auto arguments = app.arguments();
            Localization localization(nullptr, uiLanguageOverride(arguments));
            const int selected = arguments.indexOf("--language");
            const auto language =
                selected >= 0 && selected + 1 < arguments.size() ? arguments[selected + 1] : QString();
            const auto result = studio::loadDocument(arguments[i + 1], language);
            const auto bytes =
                QJsonDocument(
                    QJsonObject{{"ok", result.ok()},
                                {"questions", result.document.questions.size()},
                                {"language", result.document.language},
                                {"languages", QJsonArray::fromStringList(result.document.languages())},
                                {"error", result.error},
                                {"warnings", QJsonArray::fromStringList(result.warnings)}})
                    .toJson();
            std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
            return result.ok() ? 0 : 1;
        }
    QApplication app(argc, argv);
    app.setOrganizationName("BuzzRecomp");
    app.setApplicationName("QuestionStudio");
    app.setApplicationDisplayName("Buzz! Question Studio");
    app.setApplicationVersion(QStringLiteral(STUDIO_VERSION));
    const auto args = app.arguments();
    // BuzzSetup passes its prepared game folder; the build dialog then offers
    // that copy's runtime and PACK0100 template.
    const int gameDirectory = args.indexOf("--game-dir");
    if (gameDirectory >= 0 && gameDirectory + 1 < args.size())
        studio::setGameDirectory(args[gameDirectory + 1]);
    Localization localization(nullptr, uiLanguageOverride(args));
#ifdef Q_OS_WIN
    QFont interfaceFont(QStringLiteral("Segoe UI"));
#elif defined(Q_OS_MACOS)
    QFont interfaceFont(QStringLiteral("Helvetica Neue"));
#else
    QFont interfaceFont(QStringLiteral("Sans Serif"));
#endif
    interfaceFont.setPixelSize(13);
    app.setFont(interfaceFont);
    app.setWindowIcon(QIcon(":/studio.png"));
    app.setStyle("Fusion");
    QFile style(":/studio.qss");
    if (style.open(QIODevice::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(style.readAll()));
    // --smoke fails on any Qt warning while the interface is built and shown.
    static bool warnings = false;
    static QtMessageHandler previous = nullptr;
    previous = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &context, const QString &message) {
        if (type != QtDebugMsg && type != QtInfoMsg)
            warnings = true;
        if (previous)
            previous(type, context, message);
    });
    StudioController studio(nullptr, localization.language());
    if (args.contains("--demo") || args.contains("--smoke")) {
        const int demoLanguage = args.indexOf("--demo-language");
        studio.newProject(true, demoLanguage >= 0 ? args.value(demoLanguage + 1) : QString());
    }
    const int open = args.indexOf("--open");
    if (open >= 0 && open + 1 < args.size())
        studio.openFile(QUrl::fromLocalFile(args[open + 1]));
    QObject::connect(&localization, &Localization::languageChanged, &studio,
                     &StudioController::refreshTranslations);
    MainWindow window(studio, localization);
    if (!args.contains("--show-mods")) window.show();
    if (args.contains("--preview"))
        window.setEditorTab(1);
    if (args.contains("--tts"))
        window.openTts();
    if (args.contains("--show-omnivoice"))
        window.openOmniVoice();
    if (args.contains("--show-languages"))
        window.openProjectLanguages();
    if (args.contains("--show-categories")) // After --open has loaded the project.
        QTimer::singleShot(600, &window, [&window] { window.openPackCategories(); });
    if (args.contains("--show-mods"))
        window.openMods();
    if (args.contains("--show-build"))
        window.openExportDialog();
    const int shot = args.indexOf("--screenshot");
    if (args.contains("--smoke") || (shot >= 0 && shot + 1 < args.size()))
        QTimer::singleShot(1200, &app, [&] {
            bool saved = true;
            if (shot >= 0)
                saved = window.capture().save(args[shot + 1]);
            app.exit(warnings || !saved ? 1 : 0);
        });
    return app.exec();
}
