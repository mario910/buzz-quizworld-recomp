#include <QTableWidget>
#include "../../port/mod_strings.h"
#include "host_voice.h"
#include "controller.h"
#include "localization.h"
#include "main_window.h"
#include "omnivoice.h"
#include "pack_codec.h"
#include "pack_media.h"
#include "source_movie.h"
#include "studio_gallery.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest>
#include <algorithm>

class UiTest final : public QObject {
    Q_OBJECT
    template <typename T> static T *find(QWidget &window, const char *name) {
        return window.findChild<T *>(QString::fromLatin1(name));
    }
  private slots:
    void galleryDiscIdentity() {
        QJsonArray fields{
            QJsonObject{{"kind","disc"},{"id","eu"},{"titles","BCES00001|BCES00002"},{"match","Quiz TV"}},
            QJsonObject{{"kind","disc"},{"id","us"},{"titles","BCUS00003"}}};
        QCOMPARE(studio::gallery::identify(fields,"BCES00002",""),"eu");
        QCOMPARE(studio::gallery::identify(fields,"BCUS00003","Quiz TV"),"us");
        QCOMPARE(studio::gallery::identify(fields,"BCES00004","Buzz! Quiz-TV"),"eu");
        QVERIFY(studio::gallery::identify(fields,"","Quiz World").isEmpty());
        QVERIFY(!studio::gallery::missing({{"blocked","Studio"},{"type","studio"}}));
        QVERIFY(studio::gallery::missing({{"blocked","missing"},{"resources",QJsonObject{}}}));
    }
    void gallerySelection() {
        QDialog dialog;
        studio::gallery::Selection result;
        QJsonArray fields{QJsonObject{{"id","pick"},{"gallery","1"},{"kind","text"}}};
        auto preview=[](QJsonObject) {
            return QJsonArray{QJsonObject{{"id","One"},{"available",true}},
                              QJsonObject{{"id","Two"},{"available",true}},
                              QJsonObject{{"id","Three"},{"available",false},{"installed",true}}};
        };
        QTimer::singleShot(0,&dialog,[&]{
            auto *one=find<QToolButton>(dialog,"One");
            auto *two=find<QToolButton>(dialog,"Two");
            auto *three=find<QToolButton>(dialog,"Three");
            auto *apply=find<QPushButton>(dialog,"installSelection");
            if (!one || !two || !three || !apply || three->isEnabled()) return dialog.reject();
            one->click();
            two->click();
            if(apply->isEnabled()) return dialog.reject();
            two->click();
            apply->click();
        });
        auto code=studio::gallery::choose(dialog,fields,"Gallery",[](QString s){return s;},preview,
                                          "Install","Save","Cancel",{},result);
        QCOMPARE(code,int(QDialog::Accepted));
        QCOMPARE(result.inputs["pick"].toString(),"Two");
        QVERIFY(!result.exportFile);
    }
    void initTestCase() {
        QCoreApplication::setOrganizationName("BuzzStudioTests");
        QCoreApplication::setApplicationName("UiTests");
        QStandardPaths::setTestModeEnabled(true);
    }
    void chooseImportedRounds() {
        const auto file = QUrl::fromLocalFile(QFINDTESTDATA("fixtures/native-quiztv.pak"));
        Localization locale(nullptr, "pl");
        StudioController controller(nullptr, "pl");
        MainWindow window(controller, locale);
        QSignalSpy finished(&controller, &StudioController::importFinished);
        QSignalSpy cancelled(&controller, &StudioController::importRoundsCancelled);
        QString action;
        QTimer answer;
        connect(&answer, &QTimer::timeout, &window, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) return;
            if (auto *choice = box->findChild<QPushButton *>(action)) choice->click();
            else box->reject();
        });
        answer.start(30);
        action = "cancel";
        controller.openFile(file, false, "pl");
        QTRY_COMPARE(cancelled.size(), 1);
        QCOMPARE(controller.totalCount(), 0);
        action = "keepModRounds";
        controller.openFile(file, false, "pl");
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(controller.mediaNeeds()["rounds"].toStringList().contains("AllThatApply"));
        window.openExportDialog();
        auto *dialog = find<QDialog>(window, "buildPackDialog");
        QVERIFY(dialog);
        auto *pkg = find<QCheckBox>(*dialog, "buildSavePkg");
        auto *native = find<QCheckBox>(*dialog, "buildNativePkg");
        auto *note = find<QLabel>(*dialog, "buildNativePkgNote");
        QVERIFY(pkg && native && note);
        pkg->setChecked(true);
        QVERIFY(!native->isHidden() && native->isChecked());
        QVERIFY(!note->isHidden() && note->text().contains("EDAT"));
        native->setChecked(false);
        QVERIFY(note->text().contains("RPCS3"));
        pkg->setChecked(false);
        QVERIFY(native->isHidden());
        dialog->reject();
        action = "convertModRounds";
        controller.openFile(file, false, "pl");
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(controller.totalCount(), 2);
        QVERIFY(controller.mediaNeeds()["rounds"].toStringList().isEmpty());
        QVERIFY(controller.buildSettings()["addons"].toString().isEmpty());
        QVERIFY(controller.importWarnings().contains(studio::adaptedAnswersWarning(1)));
    }

    void localizedModsDialog() {
        for (const auto &language : Localization::languages()) {
            Localization locale(nullptr, language.first);
            StudioController controller(nullptr, language.first);
            MainWindow window(controller, locale);
            window.openMods();
            auto *button = find<QPushButton>(window, "checkModRelease");
            QVERIFY(button);
            const auto &ui = buzz_mod_ui::strings(language.first.toStdString());
            QCOMPARE(QString::fromUtf8(ui.code), language.first);
            QVERIFY(button->text().contains(QString::fromUtf8(ui.check)));
        }
    }
    void liveModsCatalog() {
        if (!qEnvironmentVariableIsSet("BUZZ_TEST_MOD_CATALOG"))
            QSKIP("Set BUZZ_TEST_MOD_CATALOG to test a live release in a temporary runtime");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid() && QDir(tmp.path()).mkpath("dev_hdd0"));
        Localization locale(nullptr, "pl");
        StudioController controller(nullptr, "pl");
        MainWindow window(controller, locale);
        window.openMods();
        auto *runtime = find<QLineEdit>(window, "modsRuntime");
        auto *list = find<QListWidget>(window, "installedMods");
        auto *repo = find<QComboBox>(window, "modRepository");
        auto *mods = find<QComboBox>(window, "catalogMods");
        auto *check = find<QPushButton>(window, "checkModRelease");
        auto *download = find<QPushButton>(window, "downloadMod");
        QVERIFY(runtime && list && repo && mods && check && download);
        runtime->setText(tmp.path());
        QCOMPARE(repo->currentText(), QString("mario910/buzz-mods"));
        check->click();
        QTRY_VERIFY_WITH_TIMEOUT(check->isEnabled(), 45000);
        QVERIFY(mods->count() >= 3);
        QTimer confirm;
        connect(&confirm, &QTimer::timeout, &window, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) return;
            if ((box->text().startsWith("https://github.com/mario910/buzz-mods/releases/download/") ||
                 box->text().startsWith("https://raw.githubusercontent.com/eftsev/BuzzQWMods/HEAD/Even%20Higher%20Stakes/")) &&
                box->text().contains(tmp.path()))
                box->button(QMessageBox::Yes)->click();
            else box->reject();
        });
        confirm.start(50);
        int installed = 0;
        for (const auto &name : {"Klasyczne rundy", "Zapamiętaj język", "Pomiń instrukcje buzzerów"}) {
            const int index = mods->findText(QString::fromUtf8(name), Qt::MatchStartsWith);
            QVERIFY(index >= 0);
            mods->setCurrentIndex(index);
            QVERIFY(!find<QLabel>(window, "catalogDescription")->text().isEmpty());
            download->click();
            ++installed;
            QTRY_COMPARE_WITH_TIMEOUT(list->count(), installed, 45000);
            QVERIFY(!list->findItems(QString::fromUtf8(name), Qt::MatchStartsWith).isEmpty());
        }
        repo->setCurrentIndex(1);
        check->click();
        QTRY_VERIFY_WITH_TIMEOUT(check->isEnabled(),45000);
        const int stakes=mods->findText("Even Higher Stakes",Qt::MatchStartsWith);
        QVERIFY(stakes>=0);
        QVERIFY(mods->findText("Character Roster Expansion",Qt::MatchStartsWith)<0);
        mods->setCurrentIndex(stakes);
        download->click();
        QTRY_COMPARE_WITH_TIMEOUT(list->count(),installed+1,45000);
        QVERIFY(!list->findItems("Even Higher Stakes",Qt::MatchStartsWith).isEmpty());
    }

    void manageModsFromStudio() {
        QTemporaryDir tmp;
        QVERIFY(QDir(tmp.path()).mkpath("dev_hdd0"));
        Localization locale(nullptr, "pl");
        StudioController controller(nullptr, "pl");
        MainWindow window(controller, locale);
        window.openMods();
        auto *runtime = find<QLineEdit>(window, "modsRuntime");
        auto *list = find<QListWidget>(window, "installedMods");
        auto *repo = find<QComboBox>(window, "modRepository");
        auto *check = find<QPushButton>(window, "checkModRelease");
        auto *download = find<QPushButton>(window, "downloadMod");
        auto *install = find<QPushButton>(window, "installClassicRounds");
        QVERIFY(runtime && list && repo && check && download && install);
        QVERIFY(find<QPushButton>(window, "installModFile"));
        runtime->setText(tmp.path());
        QCOMPARE(list->count(), 0);
        install->click();
        QCOMPARE(list->count(), 1);
        QVERIFY(list->currentItem()->text().contains("Klasyczne rundy"));
        QCOMPARE(repo->itemText(0),QString("mario910/buzz-mods"));
        QCOMPARE(repo->itemText(1),QString("eftsev/BuzzQWMods"));
        repo->setEditText("https://example.org/not/github");
        check->click();
        QVERIFY(!download->isEnabled());
        QVERIFY(find<QLabel>(window, "modsStatus")->text().contains("github.com"));
    }
    void quizTvMessagesShipInEveryInterfaceLanguage() {
        for (const auto &language : Localization::languages()) {
            if (language.first == "pl")
                continue; // Source language; no separate QM.
            QTranslator catalog;
            QVERIFY2(catalog.load(":/i18n/studio_" + language.first + ".qm"), qPrintable(language.first));
            for (const auto *key : {"Zapisz PKG (RPCS3/PS3)", "Konwertuj bez modów",
                                    "Zachowaj rundy z modem", "PKG dla RPCS3/PS3",
                                    "PKG może wymagać modów niedostępnych na PS3 i w RPCS3."})
                QVERIFY2(!catalog.translate("Main", key).isEmpty(), qPrintable(language.first));
            QVERIFY(!catalog.translate("Main", "Usuń obrazek").isEmpty());
            QVERIFY(!catalog.translate("Document", "Przypisz cztery obrazki odpowiedzi.").isEmpty());
            QVERIFY(catalog.translate("Document", "Lista poprawnych odpowiedzi musi zawierać correct_index.")
                        .contains("correct_index"));
            QVERIFY(catalog.translate("BuzzImport", "Zaimportowano %1 pytań z obrazkami w odpowiedziach.")
                        .contains("%1"));
            QVERIFY(catalog.translate("PackBuilder", "Nie znaleziono pliku %1 w kopii Buzz! Quiz TV.")
                        .contains("%1"));
        }
    }
    void interfaceLanguageFollowsTheSystemAndIsRemembered() {
        QCOMPARE(Localization::defaultLanguage(QLocale(QLocale::Polish)), QString("pl"));
        QCOMPARE(Localization::defaultLanguage(QLocale(QLocale::English)), QString("en"));
        QCOMPARE(Localization::defaultLanguage(QLocale(QLocale::German)), QString("de"));
        QCOMPARE(Localization::defaultLanguage(QLocale(QLocale::NorwegianBokmal)), QString("no"));
        QCOMPARE(Localization::defaultLanguage(QLocale(QLocale::Japanese)), QString("en"));
        QSettings().remove("interfaceLanguage");
        {
            Localization first;
            QCOMPARE(first.language(), Localization::defaultLanguage(QLocale::system()));
            first.setLanguage(first.language() == "pl" ? "en" : "pl");
        }
        const auto chosen = QSettings().value("interfaceLanguage").toString();
        QVERIFY(chosen == "pl" || chosen == "en");
        QCOMPARE(Localization().language(), chosen);
        QCOMPARE(Localization(nullptr, "en").language(), QString("en")); // --ui-language is session-only.
        QCOMPARE(QSettings().value("interfaceLanguage").toString(), chosen);
        QSettings().remove("interfaceLanguage");
    }
    void switchStudioModeAndReviewRounds() {
        QSettings().remove("advancedStudio");
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(false);
        controller.addQuestion();
        {
            MainWindow window(controller, localization);
            window.show();
            auto *mode = find<QTabBar>(window, "studioMode");
            auto *voice = window.findChild<QAction *>("openOmniVoice");
            QVERIFY(mode && voice && !voice->isVisible());
            find<QPushButton>(window, "studioCategories")->click();
            auto *categories = find<QDialog>(window, "packCategoriesDialog");
            QVERIFY(categories);
            categories->reject();
            find<QPushButton>(window, "buildPackButton")->click();
            auto *rounds = find<QDialog>(window, "roundPlansDialog");
            QVERIFY(rounds);
            find<QPushButton>(*rounds, "primary")->click();
            QTRY_VERIFY(window.findChild<QDialog *>("buildPackDialog"));
            window.findChild<QDialog *>("buildPackDialog")->reject();
            mode->setCurrentIndex(1);
            QVERIFY(voice->isVisible());
            QCOMPARE(controller.totalCount(), 1);
        }
        MainWindow again(controller, localization);
        QCOMPARE(find<QTabBar>(again, "studioMode")->currentIndex(), 1);
        QSettings().remove("advancedStudio");
    }
    void editsRegionalAvailabilityFromTheQuestionEditor() {
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(false);
        controller.setPackLanguage("en-US");
        controller.setPackLanguage("pl");
        controller.addQuestion();
        MainWindow window(controller, localization);
        window.show();
        auto *availability = find<QPushButton>(window, "questionLanguages");
        QVERIFY(availability && availability->isVisible());
        QCOMPARE(availability->text(), QString("Availability: all versions"));
        availability->click();
        auto *dialog = find<QDialog>(window, "questionAvailabilityDialog");
        QVERIFY(dialog && dialog->isVisible());
        auto *all = dialog->findChild<QCheckBox *>();
        auto *list = dialog->findChild<QListWidget *>();
        QVERIFY(all && list);
        QCOMPARE(list->count(), 2);
        QVERIFY(!list->isEnabled());
        all->setChecked(false);
        QVERIFY(list->isEnabled());
        for (auto *button : dialog->findChildren<QPushButton *>())
            if (button->text() == "Save")
                button->click();
        QCOMPARE(availability->text(), QString("Availability: pl"));
        controller.setPackLanguage("en-US");
        QCOMPARE(controller.visibleCount(), 0);
        controller.setPackLanguage("pl");
        QCOMPARE(controller.visibleCount(), 1);
        QVERIFY(availability->isVisible());
    }

    void offersMediaUpscalingForLowResolutionQuestions() {
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(true);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto imagePath = directory.filePath("picture.png");
        QImage picture(320, 240, QImage::Format_RGB32);
        picture.fill(Qt::gray);
        QVERIFY(picture.save(imagePath));
        controller.updateCurrent({{"image", QUrl::fromLocalFile(imagePath).toString()},
                                  {"video", QUrl::fromLocalFile(directory.filePath("video.mp4")).toString()}});
        MainWindow window(controller, localization);
        window.show();
        auto *action = find<QPushButton>(window, "upscaleQuestionMedia");
        QVERIFY(action && action->isVisible());
        QCOMPARE(action->text(), QString("Improve media quality…"));
        QVERIFY(!action->property("primary").toBool());
        auto *hint = find<QLabel>(*action->parentWidget(), "accent");
        QVERIFY(hint && hint->isVisible());
        QCOMPARE(hint->text(), QString("Low resolution · 320 × 240 px"));
        QVERIFY(!find<QDialog>(window, "mediaUpscaleDialog"));
        bool inspected = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = find<QDialog>(window, "mediaUpscaleDialog");
            QVERIFY(dialog);
            const auto dismiss = qScopeGuard([&] { dialog->reject(); });
            auto *scope = find<QComboBox>(*dialog, "mediaUpscaleScope");
            auto *model = find<QComboBox>(*dialog, "mediaUpscaleVideoModel");
            auto *start = find<QPushButton>(*dialog, "startMediaUpscale");
            QVERIFY(scope && model && start);
            QCOMPARE(scope->currentText(), QString("This question"));
            QVERIFY(scope->findText("Entire project") >= 0);
            QVERIFY(model->isEnabled());
            QCOMPARE(model->itemText(0), QString("Standard · Real-ESRGAN"));
            QCOMPARE(model->itemText(1), QString("Smoother motion · RealBasicVSR"));
            QVERIFY(!start->isDefault() && !start->autoDefault());
            QTest::keyClick(dialog, Qt::Key_Return);
            QVERIFY(dialog->isVisible() && !controller.busy());

            QFile style(":/studio.qss");
            QVERIFY(style.open(QIODevice::ReadOnly));
            dialog->setStyleSheet(QString::fromUtf8(style.readAll()));
            auto *progress = dialog->findChild<QProgressBar *>();
            auto *counter = find<QLabel>(*dialog, "mediaUpscaleProgressCount");
            QVERIFY(progress && counter);
            QVERIFY(!progress->isTextVisible() && !counter->isVisible());
            progress->show();
            emit controller.mediaUpscaleProgress(57, 960);
            dialog->resize(dialog->minimumWidth(), dialog->height());
            dialog->layout()->activate();
            QCOMPARE(progress->value(), 57);
            QCOMPARE(counter->text(), QString("File 57 of 960"));
            QVERIFY(counter->isVisible());
            QVERIFY(counter->height() >= counter->fontMetrics().height());
            QVERIFY(counter->geometry().bottom() < progress->geometry().top());
            inspected = true;
        });
        action->click();
        QVERIFY(inspected);
        QCOMPARE(controller.current()["image"].toString(), imagePath);
        localization.setLanguage("de");
        QTRY_COMPARE(find<QPushButton>(*window.centralWidget(), "upscaleQuestionMedia")->text(),
                     QString("Medienqualität verbessern…"));
    }
    void editsAdditionalCategoriesFromQuestionEditor() {
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(false);
        controller.addQuestion();
        MainWindow window(controller, localization);
        window.show();
        auto *add = find<QPushButton>(window, "addAlsoInCategory");
        QVERIFY(add && add->menu());
        auto *menu = add->menu();
        menu->aboutToShow();
        QAction *choice = nullptr;
        for (auto *root : menu->actions()) {
            if (!root->menu())
                continue;
            for (auto *item : root->menu()->actions())
                if (item->isEnabled()) {
                    choice = item;
                    break;
                }
            if (choice)
                break;
        }
        QVERIFY(choice);
        choice->trigger();
        const auto pairs = controller.current()["also_in"].toList();
        QCOMPARE(pairs.size(), 1);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QPushButton *remove = nullptr;
        for (auto *button : window.findChildren<QPushButton *>())
            if (button->text().endsWith(QStringLiteral("  ×"))) {
                remove = button;
                break;
            }
        QVERIFY(remove);
        remove->click();
        QVERIFY(controller.current()["also_in"].toList().isEmpty());
        controller.undo();
        QCOMPARE(controller.current()["also_in"].toList(), pairs);
    }
    void editsIndependentRoundPlansAndSavesTheProject() {
        Localization localization(nullptr, "en");
        StudioController controller;
        MainWindow window(controller, localization);
        window.show();
        auto *action = window.findChild<QAction *>("editRoundPlans");
        QVERIFY(action);
        QCOMPARE(action->text(), QString("Round plans…"));
        action->trigger();
        auto *dialog = find<QDialog>(window, "roundPlansDialog");
        QVERIFY(dialog && dialog->isVisible());
        auto *tabs = find<QTabBar>(*dialog, "roundPlanMode");
        auto *list = find<QListWidget>(*dialog, "roundPlanList");
        auto *type = find<QComboBox>(*dialog, "roundPlanType");
        auto *questionCount = find<QSpinBox>(*dialog, "roundPlanQuestionCount");
        auto *add = find<QPushButton>(*dialog, "roundPlanAdd");
        auto *remove = find<QPushButton>(*dialog, "roundPlanRemove");
        auto *down = find<QPushButton>(*dialog, "roundPlanMoveDown");
        auto *reset = find<QPushButton>(*dialog, "roundPlanReset");
        auto *save = find<QPushButton>(*dialog, "primary");
        QVERIFY(tabs && list && type && questionCount && add && remove && down && reset && save);
        QCOMPARE(add->text(), QString("Add round"));
        QCOMPARE(remove->text(), QString("Remove round"));
        QCOMPARE(questionCount->text(), QString("Default"));
        QCOMPARE(list->count(), 3);
        type->setCurrentIndex(type->findData("StopTheClockChallenge"));
        questionCount->setValue(5);
        QTest::mouseClick(down, Qt::LeftButton);
        QCOMPARE(list->currentRow(), 1);
        QCOMPARE(list->item(1)->text(), QString("Stop the Clock (5)"));
        QCOMPARE(questionCount->value(), 5);
        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(list->count(), 4);
        QCOMPARE(list->currentRow(), 2);
        QCOMPARE(type->currentData().toString(), QString("StopTheClockChallenge"));
        QCOMPARE(questionCount->value(), 0);
        questionCount->setValue(7);
        type->setCurrentIndex(type->findData("OverTheEdgeChallenge"));
        QCOMPARE(questionCount->value(), 7);
        auto *text = find<QCheckBox>(*dialog, "roundPlanText");
        auto *gradual = find<QCheckBox>(*dialog, "roundPlanGradual");
        QVERIFY(text && gradual && !text->isVisible());
        tabs->setCurrentIndex(1);
        QCOMPARE(type->count(), 11);
        list->setCurrentRow(1); // Pass the Bomb normally uses text only.
        QVERIFY(text->isVisible() && text->isChecked());
        text->click();
        QVERIFY(text->isChecked());
        gradual->click();
        QVERIFY(list->currentItem()->text().contains("custom settings", Qt::CaseInsensitive));
        gradual->click();
        list->setCurrentRow(0);
        QCOMPARE(list->count(), 7);
        QTest::mouseClick(down, Qt::LeftButton);
        QCOMPARE(list->item(1)->text(), QString("Point Builder"));
        questionCount->setValue(3);
        list->setCurrentRow(6);
        QTest::mouseClick(remove, Qt::LeftButton);
        QCOMPARE(list->count(), 6);
        QCOMPARE(list->currentRow(), 5);
        tabs->setCurrentIndex(2);
        QCOMPARE(list->count(), 4);
        QCOMPARE(type->count(), 11);
        for (const auto *name : {"PassTheBomb", "PieFight", "Eliminator", "PointStealerMix"})
            QVERIFY(type->itemText(type->findData(name)).endsWith("★"));
        QVERIFY(find<QLabel>(*dialog, "roundExtensionHint")->isVisible());
        questionCount->setValue(8);
        for (int removed = 0; removed < 3; ++removed)
            QTest::mouseClick(remove, Qt::LeftButton);
        QCOMPARE(list->count(), 1);
        QVERIFY(!remove->isEnabled());
        QTest::mouseClick(reset, Qt::LeftButton);
        QCOMPARE(list->count(), 4);
        QCOMPARE(type->currentData().toString(), QString("PointBuilder"));
        QCOMPARE(questionCount->value(), 0);
        QTest::mouseClick(add, Qt::LeftButton);
        type->setCurrentIndex(type->findData("PieFight"));
        questionCount->setValue(6);
        QCOMPARE(list->count(), 5);
        tabs->setCurrentIndex(0);
        QCOMPARE(list->count(), 4);
        list->setCurrentRow(1);
        QCOMPARE(questionCount->value(), 5);
        tabs->setCurrentIndex(1);
        QCOMPARE(list->count(), 6);
        list->setCurrentRow(1);
        QCOMPARE(questionCount->value(), 3);
        QCOMPARE(controller.roundPlans(), studio::defaultRoundPlans());
        QTest::mouseClick(save, Qt::LeftButton);
        QTRY_VERIFY(!find<QDialog>(window, "roundPlansDialog"));

        auto expected = studio::defaultRoundPlans();
        expected["1p"][1] = {"StopTheClockChallenge", 5};
        expected["1p"].insert(2, {"OverTheEdgeChallenge", 7});
        expected["4p"].swapItemsAt(0, 1);
        expected["4p"][1].questionCount = 3;
        expected["4p"].removeLast();
        expected["8p"].insert(1, {"PieFight", 6});
        QCOMPARE(controller.roundPlans(), expected);
        QVERIFY(controller.dirty());
        controller.undo();
        QCOMPARE(controller.roundPlans(), studio::defaultRoundPlans());
        controller.redo();
        QCOMPARE(controller.roundPlans(), expected);

        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto path = temp.filePath("rounds.buzz.json");
        QVERIFY(controller.saveFile(QUrl::fromLocalFile(path)));
        QCOMPARE(studio::loadDocument(path).document.roundPlans(), expected);
    }
    void optionalTuneWarpHonoursNativeOnlyExport() {
        Localization locale(nullptr, "en");
        StudioController controller(nullptr, "en");
        controller.addQuestion();
        controller.updateCurrent({{"music", QUrl::fromLocalFile(QDir::temp().filePath("song.wav")).toString()}});
        MainWindow window(controller, locale);
        window.openExportDialog();
        auto *dialog = find<QDialog>(window, "buildPackDialog");
        QVERIFY(dialog);
        auto *warp = find<QCheckBox>(*dialog, "buildAddTuneWarp");
        QVERIFY(warp && !warp->isHidden() && !warp->isChecked());
        QVERIFY(warp->text().contains("Tune Warp"));
        find<QCheckBox>(*dialog, "buildSavePkg")->setChecked(true);
        find<QCheckBox>(*dialog, "buildNativePkg")->setChecked(true);
        find<QCheckBox>(*dialog, "buildSaveCopy")->setChecked(false);
        find<QCheckBox>(*dialog, "buildInstallInGame")->setChecked(false);
        QVERIFY(!warp->isEnabled());
        find<QCheckBox>(*dialog, "buildSaveCopy")->setChecked(true);
        QVERIFY(warp->isEnabled());
        dialog->reject();
    }
    void choiceRoundsCanReplaceAndRemoveMusic() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile song(temp.filePath("clip.wav"));
        QVERIFY(song.open(QIODevice::WriteOnly));
        song.close();
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.addQuestion();
        MainWindow window(controller, localization);
        auto *add = find<QPushButton>(window, "addMusic");
        auto *remove = find<QPushButton>(window, "removeMusic");
        auto *preview = find<QPushButton>(window, "previewMusic");
        QVERIFY(add && remove && preview);
        for (const QString type : {QString("Globetrotter"), QString("Rollover")}) {
            controller.updateCurrent({{"round_type", type}, {"topic", "PL"}});
            QVERIFY(!add->isHidden() && remove->isHidden());
            controller.updateCurrent({{"music", QUrl::fromLocalFile(song.fileName()).toString()}});
            QVERIFY(!remove->isHidden() && !preview->isHidden());
            remove->click();
            QVERIFY(controller.current()["music"].toString().isEmpty());
            QVERIFY(remove->isHidden() && preview->isHidden());
        }
    }
    void choosesBuiltInRoundsAndNarrator() {
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.addQuestion();
        MainWindow window(controller, localization);
        auto *round = find<QComboBox>(window, "questionRound");
        QVERIFY(round);
        for (const auto *name : {"TopRank", "HigherLower", "FactOrFiction", "PointStealer", "AllThatApply",
                                 "Globetrotter", "Rollover", "Virus", "PicturePerfect",
                                     "TuneWarp", "WatchIt", "NameThatTune", "NameThatArtist"}) {
            const int index = round->findData(QString(name));
            QVERIFY(index > 0);
            round->activated(index);
            QCOMPARE(controller.current()["round_type"].toString(), QString(name));
            if (QString(name) == "PointStealer")
                QCOMPARE(controller.current()["answer_images"].toList().size(), 4);
            controller.undo();
            QVERIFY(controller.current()["round_type"].toString().isEmpty());
        }
        round->activated(round->findData("TopRank"));
        QCOMPARE(controller.mediaNeeds()["rounds"].toStringList(), QStringList{"TopRank"});
        auto *setup = find<QPushButton>(window, "mediaSetupButton");
        QVERIFY(setup);
        setup->click();
        auto *media = find<QCheckBox>(window, "buildMediaSetup");
        QVERIFY(media && media->isChecked());
        auto *lines = find<QPushButton>(window, "hostScripts");
        QVERIFY(lines && lines->isEnabled());
        QTimer::singleShot(0, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *line = find<QLineEdit>(*dialog, "hostLineTopRank");
            dialog->reject();
            QVERIFY(line && line->text().size() > 15);
        });
        lines->click();
        auto *narrator = find<QComboBox>(window, "roundNarration");
        QVERIFY(narrator);
        QCOMPARE(narrator->count(), 2);
        QCOMPARE(narrator->itemData(1).toString(), QString("omnivoice"));
        auto *device = find<QPushButton>(window, "omniVoiceDevice");
        QVERIFY(device);
        if (!device->isHidden()) {
            for (bool accept : {true, false}) {
                QTimer::singleShot(0, [&] {
                    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (!dialog) return;
                    auto *choices = find<QComboBox>(*dialog, "voiceDeviceChoice");
                    if (!choices) { dialog->reject(); return; }
                    choices->setCurrentIndex(accept ? 1 : 0);
                    dialog->done(accept ? QDialog::Accepted : QDialog::Rejected);
                    QCOMPARE(choices->itemData(0).toString(), QString("cpu"));
                    QCOMPARE(choices->itemData(1).toString(), QString("gpu"));
                    for (int i : {0, 1}) QVERIFY(choices->itemText(i).contains("GB"));
                });
                device->click();
                QCOMPARE(device->property("device").toString(), QString("gpu"));
            }
        }
    }
    void deselectAfterReopeningAllThatApply() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Localization localization(nullptr, "en");
        auto doc = studio::loadDocument(QFINDTESTDATA("fixtures/build-source-en.json")).document;
        QVERIFY(!doc.questions.isEmpty());
        doc.questions.resize(1);
        auto &q = doc.questions.first();
        q.extra["round_type"] = "AllThatApply";
        q.setCorrectAnswers(0b0101);
        const auto path = tmp.filePath("multiple.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(doc, path, &error), qPrintable(error));
        StudioController controller;
        controller.openFile(QUrl::fromLocalFile(path));
        QTRY_VERIFY(!controller.busy());
        MainWindow window(controller, localization);
        auto *a = find<QCheckBox>(window, "correctAnswer0");
        auto *b = find<QCheckBox>(window, "correctAnswer1");
        auto *c = find<QCheckBox>(window, "correctAnswer2");
        QVERIFY(a && b && c && a->isChecked() && !b->isChecked() && c->isChecked());
        c->click();
        QVERIFY(a->isChecked() && !b->isChecked() && !c->isChecked());
        QVERIFY(!controller.current().contains("correct_indices"));
        controller.undo();
        QVERIFY(a->isChecked() && c->isChecked());
        controller.redo();
        QVERIFY(a->isChecked() && !c->isChecked());
        b->click();
        a->click();
        QVERIFY(!a->isChecked() && b->isChecked() && !c->isChecked());
        b->click(); // Keep at least one correct answer.
        QVERIFY(b->isChecked());
        QVERIFY(controller.saveFile(QUrl::fromLocalFile(path)));
        const auto saved = studio::loadDocument(path);
        QCOMPARE(saved.document.questions.size(), 1);
        QCOMPARE(saved.document.questions.first().correct, 1);
        QVERIFY(!saved.document.questions.first().multipleCorrect());
        QVERIFY(saved.document.questions.first().allThatApply());
    }
    void editsMultipleAndPictureAnswers() {
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.addQuestion();
        MainWindow window(controller, localization);
        auto *a = find<QCheckBox>(window, "correctAnswer0");
        auto *b = find<QCheckBox>(window, "correctAnswer1");
        QVERIFY(a && b && a->isChecked());
        b->click();
        QCOMPARE(controller.current()["correct_indices"].toList().size(), 2);
        QVERIFY(a->isChecked() && b->isChecked());
        a->click();
        QCOMPARE(controller.current()["correct_index"].toInt(), 1);
        QVERIFY(!controller.current().contains("correct_indices"));
        b->click(); // The last correct answer cannot be removed.
        QVERIFY(b->isChecked());
        QTemporaryDir temp;
        const auto file = temp.filePath("answer.png");
        QImage image(12, 12, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(file));
        controller.updateCurrent({{"answer_images", QStringList{file, file, file, file}}});
        for (int i = 0; i < 4; ++i) {
            auto *picture = window.findChild<QPushButton *>(QString("answerPicture%1").arg(i));
            QVERIFY(picture && !picture->icon().isNull());
        }
        a->click(); // Picture answers always select a single correct slot.
        QVERIFY(a->isChecked() && !b->isChecked());
        controller.undo();
        QVERIFY(!a->isChecked() && b->isChecked());
    }
    void opensOptionalOmniVoiceInTheQuestionLanguage() {
        QSettings().remove("omnivoice");
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(true, "pl");
        MainWindow window(controller, localization);
        window.show();
        auto *action = window.findChild<QAction *>("openOmniVoice");
        QVERIFY(action);
        action->trigger();
        auto *dialog = find<QDialog>(window, "omniVoiceDialog");
        QVERIFY(dialog && dialog->isVisible());
        QCOMPARE(dialog->windowTitle(), QString("OmniVoice — local narration"));
        auto *language = find<QComboBox>(*dialog, "omniVoiceLanguage");
        auto *speech = find<QPlainTextEdit>(*dialog, "omniVoiceText");
        auto *batch = find<QPushButton>(*dialog, "omniVoiceBatch");
        auto *preview = find<QPushButton>(*dialog, "omniVoicePreview");
        QVERIFY(language && speech && batch && preview);
        QCOMPARE(language->currentData().toString(), QString("pl"));
        QVERIFY(language->findData("hr") >= 0);
        QVERIFY(language->findData("no") >= 0);
        QCOMPARE(speech->toPlainText(), controller.current()["question"].toString());
        QVERIFY(batch->text().startsWith("Fill missing narration"));
        QVERIFY(!batch->isEnabled() && !preview->isEnabled());
        if (studio::canInstallOmniVoice()) {
            auto *install = find<QPushButton>(*dialog, "omniVoiceInstall");
            auto *progress = dialog->findChild<QProgressBar *>();
            QVERIFY(install && progress);
            QTRY_VERIFY(install->isVisible() && install->isEnabled());
            QCOMPARE(install->text(), QString("Install OmniVoice…"));
            install->click();
            auto *confirmation = find<QMessageBox>(*dialog, "omniVoiceInstallConfirmation");
            QVERIFY(confirmation && confirmation->isVisible());
            QVERIFY(confirmation->text().contains("several GB") && confirmation->text().contains("disk space"));
            for (const auto &item : {"Python", "OmniVoice", "PyTorch", "FFmpeg", "model files", "CUDA", "ROCm"})
                QVERIFY(confirmation->informativeText().contains(item));
            QVERIFY(confirmation->informativeText().contains("noncommercial"));
            QVERIFY(confirmation->informativeText().contains("audio_tokenizer/LICENSE"));
            QStringList devices;
            for (auto *b : confirmation->buttons())
                if (b->text().contains("GB")) devices << b->text().section(' ', 0, 0);
            QVERIFY(devices.contains("CPU") && devices.contains("GPU"));
            QCOMPARE(confirmation->defaultButton()->text(), QString("Cancel"));
            QCOMPARE(confirmation->escapeButton(), confirmation->defaultButton());
            QVERIFY(!progress->isVisible());
            QTest::keyClick(confirmation, Qt::Key_Return);
            QTRY_VERIFY(!find<QMessageBox>(*dialog, "omniVoiceInstallConfirmation"));
            QVERIFY(install->isEnabled() && !progress->isVisible());
        }
        language->setCurrentIndex(language->findData("hr"));
        QVERIFY(speech->toPlainText().isEmpty());
        QVERIFY(!controller.busy());
    }
    void omniVoiceDefaultsToThePreparedGameEvenWithoutImportedQuestions() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto previousGame = studio::gameDirectory();
        const auto cleanup = qScopeGuard([previousGame] {
            studio::setGameDirectory(previousGame);
            QSettings().remove("omnivoice");
        });
        QSettings().remove("omnivoice");
        const QDir disc(temp.filePath("runtime/disc/PS3_GAME"));
        QVERIFY(disc.mkpath("USRDIR/PACK0100"));
        QFile sfo(disc.filePath("PARAM.SFO"));
        QVERIFY(sfo.open(QIODevice::WriteOnly));
        QVERIFY(sfo.write(QByteArray("\0PSF", 4) + QByteArray(16, '\0')) > 0);
        sfo.close();
        const auto makePack = [&](const QString &language, const QString &transcript) {
            using namespace studio::pack;
            const auto round = writeRound("sample", language, 100, 1, 1,
                {{1, 42, transcript, {}, {"A", "B", "C", "D"}, 2, 235, 237}});
            const auto prefix = language + "/ROUNDS/sample";
            writeArchive(disc.filePath("USRDIR/PACK0100/" + language + "PACK0100.PAK"),
                {{prefix + ".qak", round.little}, {prefix + ".hdr", round.header}, {prefix + ".hst", round.stream},
                 {language + "/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/6000000042.rsf", silentSpeech()}});
        };
        makePack("POL", "Próbka z zainstalowanej gry?");
        makePack("ENG", "Which sample is from the installed game?");
        studio::setGameDirectory(temp.path());
        studio::setOmniVoicePython(QCoreApplication::applicationFilePath());

        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(false, "pl");
        MainWindow window(controller, localization);
        window.show();
        window.openOmniVoice();
        auto *dialog = find<QDialog>(window, "omniVoiceDialog");
        QVERIFY(dialog);
        auto *language = find<QComboBox>(*dialog, "omniVoiceLanguage");
        auto *transcript = find<QPlainTextEdit>(*dialog, "omniVoiceTranscript");
        auto *reference = find<QLineEdit>(*dialog, "omniVoiceReference");
        auto *permission = find<QCheckBox>(*dialog, "omniVoicePermission");
        auto *preview = find<QPushButton>(*dialog, "omniVoicePreview");
        QVERIFY(language && transcript && reference && permission && preview);
        QTRY_VERIFY(language->isEnabled());
        QCOMPARE(language->currentData().toString(), QString("pl"));
        QCOMPARE(transcript->toPlainText(), QString("Próbka z zainstalowanej gry?"));
        const auto polishSample = reference->text();
        QVERIFY(QFileInfo(polishSample).isFile());
        QVERIFY(!studio::omniVoiceProfile("pl").ready());
        QVERIFY(!permission->isVisible() && !permission->isChecked() && preview->isEnabled());

        language->setCurrentIndex(language->findData("en"));
        QTRY_VERIFY(language->isEnabled());
        QCOMPARE(transcript->toPlainText(), QString("Which sample is from the installed game?"));
        QVERIFY(reference->text() != polishSample && QFileInfo(reference->text()).isFile());
        QVERIFY(!permission->isVisible() && !permission->isChecked() && preview->isEnabled());
        language->setCurrentIndex(language->findData("hr"));
        QTRY_VERIFY(language->isEnabled());
        QVERIFY(reference->text().isEmpty());
        QCOMPARE(controller.totalCount(), 0);
        language->setCurrentIndex(language->findData("pl"));
        QCOMPARE(reference->text(), polishSample);
        QVERIFY(!permission->isVisible() && preview->isEnabled());

        QVERIFY(studio::saveOmniVoiceProfile("pl", {polishSample, "Własna transkrypcja."}).ok());
        dialog->reject();
        QTRY_VERIFY(!find<QDialog>(window, "omniVoiceDialog"));
        window.openOmniVoice();
        dialog = find<QDialog>(window, "omniVoiceDialog");
        QVERIFY(dialog);
        QCOMPARE(find<QPlainTextEdit>(*dialog, "omniVoiceTranscript")->toPlainText(),
                 QString("Własna transkrypcja."));
        permission = find<QCheckBox>(*dialog, "omniVoicePermission");
        preview = find<QPushButton>(*dialog, "omniVoicePreview");
        QVERIFY(permission && preview);
        QVERIFY(permission->isVisible() && !permission->isChecked() && !preview->isEnabled());
        permission->setChecked(true);
        QVERIFY(preview->isEnabled());
    }
    void mediaErrorsUseInterfaceLanguage_data() {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("buildError");
        QTest::addColumn<QString>("decodeError");
        QTest::newRow("English") << QString("en")
            << QString("Question %1: This question uses media from the original game. Attach an image or video.")
            << QString("This question has no supported PS2 media reference. Reimport older video entries.");
        QTest::newRow("French") << QString("fr")
            << QString("Question %1 : Cette question utilise des médias du jeu original. Ajoutez une image ou une vidéo.")
            << QString("Cette question n’a pas de référence à un média PS2 pris en charge. Réimportez les anciennes entrées vidéo.");
        QTest::newRow("Polish") << QString("pl")
            << QString("Pytanie %1: Pytanie korzysta z nierozwiązanych mediów z gry. Przypisz obrazek lub film.")
            << QString("Pytanie nie ma obsługiwanego odwołania do mediów PS2. Zaimportuj ponownie starsze wpisy z filmami.");
    }
    void mediaErrorsUseInterfaceLanguage() {
        QFETCH(QString, language);
        QFETCH(QString, buildError);
        QFETCH(QString, decodeError);
        Localization localization(nullptr, language);
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        studio::BuildRequest request;
        request.document = studio::exampleDocument();
        QCOMPARE(request.document.language, QString("pl"));
        auto &question = request.document.questions.first();
        auto translation = question.localized();
        translation["source_media"] = QJsonArray{QJsonObject{{"type", "ps2-picture"}}};
        question.translations[question.language] = translation;
        request.templatePath = QFINDTESTDATA("fixtures/build-template.pak");
        request.outputDirectory = temp.path();

        QCOMPARE(studio::buildPack(request).error, buildError.arg(question.id));
        QCOMPARE(studio::decodeSourceQuestionMedia(question, {}).error, decodeError);
    }
    void newProjectsAndExamplesUseTheInterfaceLanguage() {
        Localization localization(nullptr, "en");
        StudioController controller(nullptr, localization.language());
        MainWindow window(controller, localization);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.openProjectLanguages();
        auto *dialog = find<QDialog>(window, "projectLanguageDialog");
        QVERIFY(dialog);
        auto *combo = find<QComboBox>(*dialog, "projectLanguageCombo");
        QCOMPARE(combo->count(), Localization::languages().size() + 1);
        QVERIFY(combo->findData("en-US") >= 0);
        QCOMPARE(combo->currentData().toString(), QString("en"));
        dialog->accept();
        QTRY_VERIFY(!find<QDialog>(window, "projectLanguageDialog"));
        QTest::mouseClick(find<QPushButton>(window, "exampleButton"), Qt::LeftButton);
        QCOMPARE(controller.current()["question"].toString(), QString("How many planets orbit the Sun?"));
        controller.newProject();
        controller.setPackLanguage("fr");
        QVERIFY(!controller.dirty());
        QTest::mouseClick(find<QPushButton>(window, "exampleButton"), Qt::LeftButton);
        QCOMPARE(controller.packLanguage(), QString("fr"));
        QCOMPARE(controller.current()["question"].toString(), QString::fromUtf8("Combien de planètes tournent autour du Soleil ?"));
        localization.setLanguage("de");
        QCOMPARE(controller.packLanguage(), QString("fr"));
        controller.newProject(true);
        QCOMPARE(controller.packLanguage(), QString("de"));
        QCOMPARE(controller.current()["question"].toString(), QString("Wie viele Planeten umkreisen die Sonne?"));
    }
    void importRecoveryStaysInTheWizardAndReportsRemainingMedia() {
        if (studio::configuredMediaFfmpeg().isEmpty())
            QSKIP("FFmpeg not installed.");
        Localization localization(nullptr, "en");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto document = studio::loadDocument(QFINDTESTDATA("fixtures/build-source-en.json")).document;
        auto &question = document.questions.first();
        auto variant = question.localized();
        variant["source_media"] = QJsonArray{QJsonObject{{"type", "psp-video"},
            {"archive", temp.filePath("missing.iso")}, {"entry", "missing.pmf"}}};
        question.translations[question.language] = variant;
        const auto imagePath = temp.filePath("picture.png");
        QImage picture(320, 240, QImage::Format_RGB32);
        picture.fill(Qt::gray);
        QVERIFY(picture.save(imagePath));
        auto &illustrated = document.questions.last();
        illustrated.image = imagePath;
        illustrated.translations[illustrated.language] = illustrated.localized();
        const auto path = temp.filePath("media.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(document, path, &error), qPrintable(error));
        StudioController controller(nullptr, "en");
        MainWindow window(controller, localization);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::mouseClick(find<QPushButton>(window, "emptyImportWizardButton"), Qt::LeftButton);
        auto *wizard = find<QDialog>(window, "importWizard");
        QVERIFY(wizard);
        find<QLineEdit>(*wizard, "importSourcePath")->setText(path);
        auto *next = find<QPushButton>(*wizard, "importNext");
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(find<QComboBox>(*wizard, "importDestination")->isVisible());
        QTest::mouseClick(next, Qt::LeftButton);
        auto *recover = find<QPushButton>(*wizard, "importRecoverMedia");
        QVERIFY(recover);
        QTRY_VERIFY(recover->isVisible());
        auto *upscale = find<QPushButton>(*wizard, "upscaleImportedMedia");
        QVERIFY(upscale && upscale->isVisible());
        QVERIFY(!upscale->isDefault() && !upscale->autoDefault());
        QVERIFY(!find<QDialog>(*wizard, "mediaUpscaleDialog"));
        QVERIFY(recover->isDefault());
        QCOMPARE(next->text(), QString("Skip and go to the editor"));
        QCOMPARE(controller.sourceMediaStatus().recoverable, 1);
        QTest::mouseClick(recover, Qt::LeftButton);
        QTRY_COMPARE(next->text(), QString("Go to the editor"));
        QVERIFY(wizard->isVisible());
        QVERIFY(!find<QDialog>(window, "unresolvedMediaDialog"));
        const auto labels = wizard->findChildren<QLabel *>();
        QVERIFY(std::any_of(labels.cbegin(), labels.cend(), [](const QLabel *label) {
            return label->isVisible() && label->text() == "Images or videos still missing after recovery: 1";
        }));
        bool offersLastImport = false;
        QTimer::singleShot(0, wizard, [&] {
            if (auto *dialog = find<QDialog>(*wizard, "mediaUpscaleDialog")) {
                if (auto *scope = find<QComboBox>(*dialog, "mediaUpscaleScope"))
                    offersLastImport = scope->currentText() == "Last import";
                dialog->reject();
            }
        });
        upscale->click();
        QVERIFY(offersLastImport);
        auto *copy = find<QPushButton>(*wizard, "copyImportReport");
        QVERIFY(copy && copy->isVisible());
        QCOMPARE(copy->text(), QString("Copy import report"));
        QTest::mouseClick(copy, Qt::LeftButton);
        const auto report = QApplication::clipboard()->text();
        QVERIFY(report.contains("Images or videos still missing after recovery: 1"));
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(!find<QDialog>(window, "importWizard"));
        auto *play = find<QPushButton>(window, "previewVideo");
        QVERIFY(play && play->isVisible());
        QCOMPARE(play->text(), QString("Play"));
        const auto editorLabels = window.findChildren<QLabel *>();
        QVERIFY(std::any_of(editorLabels.cbegin(), editorLabels.cend(), [](const QLabel *label) {
            return label->isVisible() && label->text() == "Click Play next to the video to recover it from the game.";
        }));
    }
    void buildSkipsUnresolvedMediaAndLinksToTheQuestion() {
        Localization localization(nullptr, "en");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto document = studio::loadDocument(QFINDTESTDATA("fixtures/build-source-en.json")).document;
        QCOMPARE(document.questions.size(), 2);
        auto &question = document.questions[1];
        auto variant = question.localized();
        variant["source_media"] = QJsonArray{QJsonObject{{"type", "ps2-picture"}}};
        question.translations[question.language] = variant;
        const auto path = temp.filePath("media.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(document, path, &error), qPrintable(error));
        StudioController controller;
        MainWindow window(controller, localization);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        QTest::mouseClick(find<QPushButton>(window, "emptyImportWizardButton"), Qt::LeftButton);
        auto *wizard = find<QDialog>(window, "importWizard");
        QVERIFY(wizard && wizard->isVisible());
        find<QLineEdit>(*wizard, "importSourcePath")->setText(QUrl::fromLocalFile(path).toString());
        auto *next = find<QPushButton>(*wizard, "importNext");
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(find<QComboBox>(*wizard, "importDestination")->isVisible());
        QVERIFY(!find<QComboBox>(*wizard, "importLanguageCombo")->isVisible());
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_COMPARE(next->text(), QString("Go to the editor"));
        QVERIFY(!find<QPushButton>(*wizard, "importRecoverMedia")->isVisible());
        auto *build = find<QPushButton>(*wizard, "importBuildPack");
        QVERIFY(build && build->isVisible());
        QTest::mouseClick(build, Qt::LeftButton);
        QTRY_VERIFY(!find<QDialog>(window, "importWizard"));

        QVERIFY(find<QPushButton>(window, "recoverSourceMedia")->isVisible());
        auto *dialog = find<QDialog>(window, "buildPackDialog");
        QVERIFY(dialog && dialog->isVisible());
        auto *readiness = find<QLabel>(*dialog, "buildReadiness");
        QVERIFY(readiness);
        QTRY_COMPARE(readiness->text(), QString("Ready: 1"));
        QCOMPARE(find<QPushButton>(*dialog, "reviewBuildIssues")->text(), QString("Needs fixes: 1"));
        QVERIFY(!find<QPushButton>(*dialog, "buildRecoverMedia"));
        find<QLineEdit>(*dialog, "buildTemplatePath")->setText(QFINDTESTDATA("fixtures/build-template.pak"));
        find<QLineEdit>(*dialog, "buildOutputPath")->setText(temp.filePath("output"));
        QVERIFY(find<QCheckBox>(*dialog, "buildSaveCopy")->isChecked());
        QVERIFY(!find<QCheckBox>(*dialog, "buildInstallInGame")->isChecked());
        find<QCheckBox>(*dialog, "automaticPackNumber")->setChecked(false);
        find<QSpinBox>(*dialog, "buildPackNumber")->setValue(103);
        find<QSpinBox>(*dialog, "buildCategoryBase")->setValue(700);
        QSignalSpy finished(&controller, &StudioController::packFinished);
        QTest::mouseClick(find<QPushButton>(*dialog, "startPackBuild"), Qt::LeftButton);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(controller.lastBuild()["questions"].toInt(), 1);
        QVERIFY(controller.lastBuild()["installedPath"].toString().isEmpty());
        QCOMPARE(controller.totalCount(), 2);
        dialog = find<QDialog>(window, "packResultDialog");
        QVERIFY(dialog && dialog->isVisible());
        auto *list = find<QListWidget>(*dialog, "buildExcludedQuestions");
        QVERIFY(list);
        QCOMPARE(list->count(), 1);
        QVERIFY(list->item(0)->text().contains("Attach an image or video."));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualItemRect(list->item(0)).center());
        QTRY_COMPARE(controller.current()["id"].toString(), question.id);
        QTRY_VERIFY(!find<QDialog>(window, "packResultDialog"));

        const auto previousPack = controller.lastBuild()["path"].toString();
        QVERIFY(QFileInfo::exists(previousPack));
        controller.select(document.questions.first().id);
        controller.updateCurrent({{"question", ""}});
        window.openExportDialog();
        dialog = find<QDialog>(window, "buildPackDialog");
        QVERIFY(dialog && dialog->isVisible());
        readiness = find<QLabel>(*dialog, "buildReadiness");
        QVERIFY(readiness);
        QTRY_COMPARE(readiness->text(), QString("Ready: 0"));
        QCOMPARE(find<QPushButton>(*dialog, "reviewBuildIssues")->text(), QString("Needs fixes: 2"));
        QSignalSpy review(&controller, &StudioController::packReviewRequired);
        QTest::mouseClick(find<QPushButton>(*dialog, "startPackBuild"), Qt::LeftButton);
        QTRY_COMPARE(review.size(), 1);
        QCOMPARE(finished.size(), 1);
        auto *report = find<QDialog>(window, "packResultDialog");
        QVERIFY(report && report->isVisible());
        QCOMPARE(report->windowTitle(), QString("Pack was not built"));
        QCOMPARE(find<QListWidget>(*report, "buildExcludedQuestions")->count(), 2);
        QVERIFY(QFileInfo::exists(previousPack));
    }
    void reviewsBuildIssuesAndReturnsToTheSameBuildSettings() {
        Localization localization(nullptr, "en");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto document = studio::loadDocument(QFINDTESTDATA("fixtures/build-source-en.json")).document;
        QCOMPARE(document.questions.size(), 2);
        const auto firstText = document.questions[0].text;
        document.questions[0].text.clear();
        document.questions[1].categoryId = 0;
        const auto project = temp.filePath("review.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(document, project, &error), qPrintable(error));
        StudioController controller;
        controller.openFile(QUrl::fromLocalFile(project));
        QTRY_VERIFY(!controller.busy());
        MainWindow window(controller, localization);
        QFile style(":/studio.qss");
        QVERIFY(style.open(QIODevice::ReadOnly));
        window.setStyleSheet(QString::fromUtf8(style.readAll()));
        window.resize(1120, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.openExportDialog();
        auto *build = find<QDialog>(window, "buildPackDialog");
        QVERIFY(build && build->isVisible());
        const auto templatePath = QFINDTESTDATA("fixtures/build-template.pak");
        const auto output = temp.filePath("keep-this-path");
        find<QLineEdit>(*build, "buildPackName")->setText("Review pack");
        find<QLineEdit>(*build, "buildTemplatePath")->setText(templatePath);
        find<QLineEdit>(*build, "buildOutputPath")->setText(output);
        find<QCheckBox>(*build, "buildSaveCopy")->setChecked(false);
        find<QCheckBox>(*build, "buildInstallInGame")->setChecked(true);
        find<QCheckBox>(*build, "automaticPackNumber")->setChecked(false);
        find<QSpinBox>(*build, "buildPackNumber")->setValue(415);
        find<QCheckBox>(*build, "buildAdvanced")->setChecked(true);
        QVERIFY(!find<QCheckBox>(*build, "buildQuizTvRoundMedia")->isChecked());
        find<QCheckBox>(*build, "buildQuizTvRoundMedia")->setChecked(true);
        find<QLineEdit>(*build, "buildQuizTvSource")->setText("example-quiz-tv.iso");
        find<QSpinBox>(*build, "buildCategoryBase")->setValue(732);
        QVERIFY(build->height() <= window.height() - 48);
        auto *counter = find<QPushButton>(*build, "reviewBuildIssues");
        QVERIFY(counter);
        QTRY_VERIFY(counter->isVisible());
        QCOMPARE(counter->text(), QString("Needs fixes: 2"));
        QTest::mouseClick(counter, Qt::LeftButton);

        auto *issues = find<QDialog>(window, "buildIssuesDialog");
        QVERIFY(issues && issues->isVisible());
        QVERIFY(issues->height() <= window.height() - 48);
        auto *list = find<QListWidget>(*issues, "buildIssuesList");
        QVERIFY(list);
        QCOMPARE(list->count(), 2);
        auto *reason = find<QLabel>(*issues, "buildIssueDetails");
        QVERIFY(reason && !reason->text().isEmpty());
        const auto firstReason = reason->text();
        QTest::keyClick(list, Qt::Key_Down);
        QCOMPARE(list->currentRow(), 1);
        QTRY_COMPARE(reason->text(), QString("Choose a category and subcategory for this question."));
        QTest::keyClick(list, Qt::Key_Up);
        QCOMPARE(reason->text(), firstReason);
        QTest::keyClick(list, Qt::Key_Return);
        QTRY_VERIFY(!find<QDialog>(window, "buildIssuesDialog"));

        auto *panel = find<QWidget>(window, "buildReviewPanel");
        QVERIFY(panel && panel->isVisible());
        auto *liveReason = find<QLabel>(*panel, "buildReviewReason");
        QVERIFY(liveReason);
        QCOMPARE(liveReason->text(), firstReason);
        auto *next = find<QPushButton>(*panel, "nextBuildIssue");
        auto *previous = find<QPushButton>(*panel, "previousBuildIssue");
        QVERIFY(next && next->isEnabled() && previous && !previous->isEnabled());
        find<QPlainTextEdit>(window, "questionText")->setPlainText(firstText);
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(controller.current()["id"].toString(), document.questions[1].id);
        QCOMPARE(liveReason->text(), QString("Choose a category and subcategory for this question."));
        QVERIFY(!next->isEnabled());
        QTest::mouseClick(previous, Qt::LeftButton);
        QCOMPARE(controller.current()["question"].toString(), firstText);
        QCOMPARE(liveReason->text(), QString("Fixed"));

        QTest::mouseClick(find<QPushButton>(*panel, "resumeBuildAfterReview"), Qt::LeftButton);
        QTRY_VERIFY((build = find<QDialog>(window, "buildPackDialog")) && build->isVisible());
        QVERIFY(!panel->isVisible());
        QCOMPARE(find<QLineEdit>(*build, "buildPackName")->text(), QString("Review pack"));
        QCOMPARE(find<QLineEdit>(*build, "buildTemplatePath")->text(), templatePath);
        QCOMPARE(find<QLineEdit>(*build, "buildOutputPath")->text(), output);
        QVERIFY(!find<QCheckBox>(*build, "buildSaveCopy")->isChecked());
        QVERIFY(find<QCheckBox>(*build, "buildInstallInGame")->isChecked());
        QCOMPARE(find<QSpinBox>(*build, "buildPackNumber")->value(), 415);
        QCOMPARE(find<QSpinBox>(*build, "buildCategoryBase")->value(), 732);
        QVERIFY(find<QCheckBox>(*build, "buildAdvanced")->isChecked());
        QVERIFY(find<QCheckBox>(*build, "buildQuizTvRoundMedia")->isChecked());
        QCOMPARE(find<QLineEdit>(*build, "buildQuizTvSource")->text(), QStringLiteral("example-quiz-tv.iso"));
        counter = find<QPushButton>(*build, "reviewBuildIssues");
        QTRY_VERIFY(counter->isVisible());
        QCOMPARE(counter->text(), QString("Needs fixes: 1"));
    }
    void assignsAnEntireSourceSectionFromTheImportSummary() {
        Localization localization(nullptr, "en");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto gameFile = temp.filePath("game.json");
        const auto question = [](const QString &id, const QString &section, const QString &subcategory) {
            const QJsonObject text{{"question", id}, {"answers", QJsonArray{"A", "B", "C", "D"}}, {"correct_index", 0}};
            return QJsonObject{{"id", id}, {"category", QJsonArray{section, subcategory}},
                               {"langs", QJsonObject{{"en", text}}}};
        };
        const QJsonArray questions{question("one", "World", "Geography"),
                                   question("two", "World", "History"),
                                   question("three", "Music", "Classical")};
        QFile source(gameFile);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QVERIFY(source.write(QJsonDocument(QJsonObject{{"questions", questions}}).toJson()) > 0);
        source.close();
        StudioController controller;
        MainWindow window(controller, localization);
        window.resize(1120, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::mouseClick(find<QPushButton>(window, "emptyImportWizardButton"), Qt::LeftButton);
        auto *wizard = find<QDialog>(window, "importWizard");
        QVERIFY(wizard && wizard->isVisible());
        find<QLineEdit>(*wizard, "importSourcePath")->setText(gameFile);
        auto *next = find<QPushButton>(*wizard, "importNext");
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(find<QComboBox>(*wizard, "importDestination")->isVisible());
        QTest::mouseClick(next, Qt::LeftButton);
        auto *entry = find<QPushButton>(*wizard, "assignImportedCategories");
        QVERIFY(entry);
        QTRY_VERIFY(entry->isVisible());
        QCOMPARE(entry->text(), QString("Change category assignments…"));
        QCOMPARE(controller.importedQuestionsWithGameCategory(), 3);
        controller.select("one");
        const int firstOriginal = controller.current()["category"].toInt();
        controller.select("two");
        const int secondOriginal = controller.current()["category"].toInt();
        controller.select("three");
        const int musicOriginal = controller.current()["category"].toInt();
        QVERIFY(studio::isCustomCategory(firstOriginal) && studio::isCustomCategory(secondOriginal) &&
                studio::isCustomCategory(musicOriginal));
        QTest::mouseClick(entry, Qt::LeftButton);

        auto *dialog = find<QDialog>(*wizard, "importedCategoriesDialog");
        QVERIFY(dialog && dialog->isVisible());
        QVERIFY(dialog->height() <= window.height() - 48);
        auto *tree = find<QTreeWidget>(*dialog, "importedCategorySections");
        QVERIFY(tree && tree->topLevelItemCount() == 1);
        auto *game = tree->topLevelItem(0);
        QCOMPARE(game->text(0), QString("Knowledge Is Power"));
        QCOMPARE(game->childCount(), 2);
        auto *section = game->child(1);
        QCOMPARE(section->text(0), QString("World"));
        QCOMPARE(section->childCount(), 2);
        tree->setCurrentItem(section);
        auto *apply = find<QPushButton>(*dialog, "applyImportedCategory");
        QVERIFY(apply && !apply->isEnabled());
        auto *subject = find<QComboBox>(*dialog, "importedCategorySubject");
        subject->setCurrentIndex(subject->findData(250));
        auto *child = find<QComboBox>(*dialog, "importedCategoryChild");
        child->setCurrentIndex(child->findData(253));
        QVERIFY(apply->isEnabled());
        QCOMPARE(apply->text(), QString("Assign category (2)"));
        QTest::mouseClick(apply, Qt::LeftButton);
        for (const QString &id : {QString("one"), QString("two")}) {
            controller.select(id);
            QCOMPARE(controller.current()["subject"].toInt(), 250);
            QCOMPARE(controller.current()["category"].toInt(), 253);
        }
        controller.select("three");
        QCOMPARE(controller.current()["category"].toInt(), musicOriginal);
        dialog->reject();
        QTRY_VERIFY(wizard->isVisible());
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(!find<QDialog>(window, "importWizard"));
        controller.undo();
        controller.select("one");
        QCOMPARE(controller.current()["category"].toInt(), firstOriginal);
        controller.select("two");
        QCOMPARE(controller.current()["category"].toInt(), secondOriginal);
    }
    void importWizardReviewsAndAppendsWithoutReplacingTheProject() {
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(true);
        controller.updateCurrent({{"question", "An unsaved edit"}});
        const auto originalId = controller.current()["id"].toString();
        const int originalCount = controller.totalCount();
        MainWindow window(controller, localization);
        window.resize(1120, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *open = find<QPushButton>(window, "openImportWizardButton");
        QVERIFY(open && open->isVisible());
        QTest::mouseClick(open, Qt::LeftButton);
        auto *wizard = find<QDialog>(window, "importWizard");
        QVERIFY(wizard && wizard->isVisible());
        QCOMPARE(wizard->windowTitle(), QString("Import questions"));
        auto *source = find<QLineEdit>(*wizard, "importSourcePath");
        auto *next = find<QPushButton>(*wizard, "importNext");
        auto *back = find<QPushButton>(*wizard, "importBack");
        auto *languages = find<QComboBox>(*wizard, "importLanguageCombo");
        auto *destination = find<QComboBox>(*wizard, "importDestination");
        auto *error = find<QLabel>(*wizard, "issues");
        QVERIFY(source && next && back && languages && destination && error);
        QVERIFY(!next->isEnabled());

        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        source->setText(temp.filePath("missing.pak"));
        QTest::mouseClick(next, Qt::LeftButton);
        QVERIFY(error->isVisible());
        QCOMPARE(error->text(), QString("Choose an existing question file or supported game folder."));
        QFile corrupt(temp.filePath("invalid.json"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("invalid file");
        corrupt.close();
        source->setText(corrupt.fileName());
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(error->isVisible());
        QCOMPARE(error->text(), QString("Invalid JSON."));

        const auto pack = QFINDTESTDATA("fixtures/native-multilingual.pak");
        QVERIFY(!pack.isEmpty());
        source->setText('"' + QDir::toNativeSeparators(pack) + '"');
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(languages->isVisible());
        QCOMPARE(languages->count(), 2);
        QCOMPARE(languages->currentData().toString(), QString("pl"));
        QVERIFY(destination->currentData().toBool());
        QVERIFY(wizard->height() <= window.height() - 48);
        QTest::mouseClick(back, Qt::LeftButton);
        QVERIFY(source->isVisible());
        QCOMPARE(source->text(), '"' + QDir::toNativeSeparators(pack) + '"');
        QCOMPARE(controller.totalCount(), originalCount);

        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(languages->isVisible());
        languages->setCurrentIndex(languages->findData("en"));
        QSignalSpy finished(&controller, &StudioController::importFinished);

        destination->setCurrentIndex(destination->findData(false));
        bool askedToSave = false;
        QTimer::singleShot(0, wizard, [&] {
            if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                askedToSave = prompt->parentWidget() == wizard;
                prompt->reject();
            }
        });
        QTest::mouseClick(next, Qt::LeftButton);
        QVERIFY(askedToSave);
        QCOMPARE(finished.size(), 0);
        QCOMPARE(controller.current()["question"].toString(), QString("An unsaved edit"));
        QVERIFY(languages->isVisible());

        destination->setCurrentIndex(destination->findData(true));
        languages->setCurrentIndex(languages->findData("en"));
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.takeFirst(), QVariantList({1, 0, 0}));
        QCOMPARE(controller.totalCount(), originalCount + 1);
        QCOMPARE(controller.current()["id"].toString(), originalId);
        QCOMPARE(next->text(), QString("Go to the editor"));
        QVERIFY(!find<QPushButton>(*wizard, "importBuildPack")->isVisible());
        const auto summaryLabels = wizard->findChildren<QLabel *>();
        QVERIFY(std::any_of(summaryLabels.cbegin(), summaryLabels.cend(), [](const auto *label) {
            return label->isVisible() && label->text().startsWith("To see this version of the questions");
        }));
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_VERIFY(!find<QDialog>(window, "importWizard"));

        // Import the same variant again. It reports the duplicate and leaves the saved project clean.
        QVERIFY(controller.saveFile(QUrl::fromLocalFile(temp.filePath("current.buzz.json"))));
        QTest::mouseClick(open, Qt::LeftButton);
        wizard = find<QDialog>(window, "importWizard");
        QVERIFY(wizard && wizard->isVisible());
        find<QLineEdit>(*wizard, "importSourcePath")->setText(pack);
        next = find<QPushButton>(*wizard, "importNext");
        QTest::mouseClick(next, Qt::LeftButton);
        languages = find<QComboBox>(*wizard, "importLanguageCombo");
        QTRY_VERIFY(languages->isVisible());
        languages->setCurrentIndex(languages->findData("en"));
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.takeFirst(), QVariantList({0, 0, 1}));
        QVERIFY(!controller.dirty());
    }
    void importWizardFindsThePacksInAnExtractedPs3Folder() {
        Localization localization(nullptr, "en");
        StudioController controller;
        MainWindow window(controller, localization);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *start = find<QPushButton>(window, "emptyImportWizardButton");
        QVERIFY(start && start->isVisible());
        QTest::mouseClick(start, Qt::LeftButton);
        auto *wizard = find<QDialog>(window, "importWizard");
        QVERIFY(wizard && wizard->isVisible());

        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(QDir(temp.path()).mkpath("PS3_GAME/USRDIR/PACK0002"));
        QFile sfo(temp.filePath("PS3_GAME/PARAM.SFO"));
        QVERIFY(sfo.open(QIODevice::WriteOnly));
        sfo.close();
        QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/native-multilingual.pak"),
                            temp.filePath("PS3_GAME/USRDIR/PACK0002/ENGPACK0002.PAK")));
        find<QLineEdit>(*wizard, "importSourcePath")->setText(temp.path());
        auto *next = find<QPushButton>(*wizard, "importNext");
        QTest::mouseClick(next, Qt::LeftButton);
        auto *languages = find<QComboBox>(*wizard, "importLanguageCombo");
        QTRY_VERIFY(languages->isVisible());
        QCOMPARE(languages->currentData().toString(), QString("en"));
        QVERIFY(!find<QComboBox>(*wizard, "importDestination")->currentData().toBool());
        QSignalSpy finished(&controller, &StudioController::importFinished);
        QTest::mouseClick(next, Qt::LeftButton);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(controller.totalCount(), 1);
        QCOMPARE(controller.current()["question"].toString(), QString("Which letter comes first?"));
        QVERIFY(find<QPushButton>(*wizard, "importBuildPack")->isVisible());
    }
    void editingImportingAndBuildingThroughTheWindow() {
        StudioController controller;
        Localization localization;
        localization.setLanguage("pl");
        connect(&localization, &Localization::languageChanged, &controller, &StudioController::refreshTranslations);
        controller.newProject(true);
        const auto firstId = controller.current()["id"].toString();
        MainWindow window(controller, localization);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        window.openProjectLanguages();
        QDialog *dialog = nullptr;
        QTRY_VERIFY((dialog = find<QDialog>(window, "projectLanguageDialog")) && dialog->isVisible());
        QCOMPARE(find<QComboBox>(window, "projectLanguageCombo")->currentData().toString(), QString("pl"));
        dialog->close();

        // Typing, then picking another question, commits the edit first.
        auto *text = find<QPlainTextEdit>(window, "questionText");
        auto *list = find<QListView>(window, "questionList");
        QVERIFY(text && list);
        const auto secondIndex = list->model()->index(1, 0);
        const auto secondId = secondIndex.data(QuestionModel::Uid).toString();
        controller.select(secondId);
        const auto secondOriginal = controller.current()["question"].toString();
        controller.select(firstId);
        text->setFocus();
        text->selectAll();
        QTest::keyClick(text, Qt::Key_X);
        QCOMPARE(text->toPlainText(), QString("x"));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualRect(secondIndex).center());
        QTRY_COMPARE(controller.current()["id"].toString(), secondId);
        QCOMPARE(controller.current()["question"].toString(), secondOriginal);
        QCOMPARE(text->toPlainText(), secondOriginal);
        controller.select(firstId);
        QCOMPARE(controller.current()["question"].toString(), QString("x"));
        QCOMPARE(text->toPlainText(), QString("x"));
        // Saving while still typing uses the same commit path.
        text->setFocus();
        text->selectAll();
        QTest::keyClick(text, Qt::Key_Y);
        window.commitEdits();
        QCOMPARE(controller.current()["question"].toString(), QString("y"));
        QTemporaryDir temp;
        const auto path = temp.filePath("edited.buzz.json");
        QVERIFY(controller.saveFile(QUrl::fromLocalFile(path)));
        const auto result = studio::loadDocument(path);
        QVERIFY(result.ok());
        QCOMPARE(result.document.questions[0].text, QString("y"));
        QCOMPARE(result.document.questions[1].text, secondOriginal);

        // Interface language switches live and leaves the content untouched.
        const auto beforeTranslation = studio::serialize(studio::loadDocument(path).document);
        localization.setLanguage("en");
        QTRY_COMPARE(find<QPushButton>(window, "openLibraryButton")->text(), QString("Open"));
        QCOMPARE(controller.packLanguage(), QString("pl"));
        QCOMPARE(controller.current()["question"].toString(), QString("y"));
        QVERIFY(!controller.dirty());
        QVERIFY(controller.saveFile(QUrl::fromLocalFile(path)));
        QCOMPARE(studio::serialize(studio::loadDocument(path).document), beforeTranslation);
        localization.setLanguage("pl");
        QTRY_COMPARE(find<QPushButton>(window, "openLibraryButton")->text(), QString::fromUtf8("Otwórz"));
        QTRY_COMPARE(find<QPlainTextEdit>(window, "questionText")->toPlainText(), QString("y"));

        window.openTts();
        QTRY_VERIFY((dialog = find<QDialog>(window, "ttsDialog")) && dialog->isVisible());
        QCOMPARE(find<QPlainTextEdit>(window, "ttsText")->toPlainText(), QString("y"));
        dialog->close();

        // A multilingual source asks for the language to import.
        controller.prepareImport(QUrl::fromLocalFile(QFINDTESTDATA("fixtures/native-multilingual.pak")));
        QTRY_VERIFY((dialog = find<QDialog>(window, "importLanguageDialog")) && dialog->isVisible());
        auto *languages = find<QComboBox>(window, "importLanguageCombo");
        QCOMPARE(languages->currentData().toString(), QString("pl"));
        languages->setCurrentIndex(0); // Sorted detected choices: en, pl.
        QCOMPARE(languages->currentData().toString(), QString("en"));
        dialog->accept();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.packLanguage(), QString("en"));
        QCOMPARE(controller.current()["question"].toString(), QString("Which letter comes first?"));

        // Build and install a named pack through the dialog.
        localization.setLanguage("en");
        QTRY_COMPARE(find<QPushButton>(window, "openLibraryButton")->text(), QString("Open"));
        const auto runtime = temp.filePath("runtime");
        QVERIFY(QDir().mkpath(runtime + "/dev_hdd0"));
        window.openExportDialog();
        QTRY_VERIFY((dialog = find<QDialog>(window, "buildPackDialog")) && dialog->isVisible());
        find<QLineEdit>(window, "buildTemplatePath")->setText(QFINDTESTDATA("fixtures/build-template.pak"));
        find<QLineEdit>(window, "buildOutputPath")->setText(temp.filePath("packs"));
        find<QLineEdit>(window, "buildRuntimePath")->setText(runtime);
        auto *saveCopy = find<QCheckBox>(*dialog, "buildSaveCopy");
        auto *installInGame = find<QCheckBox>(*dialog, "buildInstallInGame");
        auto *start = find<QPushButton>(*dialog, "startPackBuild");
        QVERIFY(saveCopy && installInGame && start);
        QCOMPARE(start->text(), QString("Build"));
        saveCopy->setChecked(false);
        QVERIFY(!start->isEnabled());
        saveCopy->setChecked(true);
        installInGame->setChecked(true);
        auto *buildTitle = find<QComboBox>(window, "buildTitleId");
        QVERIFY(buildTitle && buildTitle->findText("BCES00440") >= 0);
        buildTitle->setCurrentText("BCUS98209");
        QVERIFY(find<QCheckBox>(*dialog, "automaticPackNumber")->isChecked());
        QCOMPARE(find<QSpinBox>(*dialog, "buildPackNumber")->value(), 101);
        find<QLineEdit>(window, "buildPackName")->setText("Hollywood: Film/TV");
        QVERIFY(!find<QLabel>(window, "buildInstallWarning")->isVisible());
        QSignalSpy built(&controller, &StudioController::packFinished);
        QVERIFY(start && start->isEnabled());
        QTest::mouseClick(start, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(built.count(), 1, 10000);
        const auto builtPath = controller.lastBuild()["path"].toString();
        QVERIFY(QFileInfo::exists(builtPath));
        QVERIFY(builtPath.endsWith("/packs/PACK0101 - Hollywood_ Film_TV/ENGPACK0101.edat"));
        const auto installedPath = controller.lastBuild()["installedPath"].toString();
        QVERIFY(QFileInfo::exists(installedPath));
        QVERIFY(installedPath.endsWith("/BCUS98209/USRDIR/PACK0101/ENGPACK0101.edat"));
        QCOMPARE(controller.packTitle(), QString("Hollywood: Film/TV"));
        QCOMPARE(controller.current()["question"].toString(), QString("Which letter comes first?"));
        QTRY_VERIFY((dialog = find<QDialog>(window, "packResultDialog")) && dialog->isVisible());
        const auto paths = find<QPlainTextEdit>(*dialog, "packResultPaths")->toPlainText();
        QVERIFY(paths.contains("Saved copy\n" + QDir::toNativeSeparators(builtPath)));
        QVERIFY(paths.contains("Game copy\n" + QDir::toNativeSeparators(installedPath)));
        dialog->close();
        QTRY_VERIFY(!find<QDialog>(window, "packResultDialog"));

        // The warning follows the selected installation target and pack number.
        window.resize(1120, 760);
        window.openExportDialog();
        QTRY_VERIFY((dialog = find<QDialog>(window, "buildPackDialog")) && dialog->isVisible());
        auto *warning = find<QLabel>(*dialog, "buildInstallWarning");
        QVERIFY(warning && !warning->isVisible());
        find<QCheckBox>(*dialog, "buildInstallInGame")->setChecked(true);
        QVERIFY(warning->isVisible());
        QVERIFY(warning->text().contains("ENGPACK0101.edat"));
        auto *automatic = find<QCheckBox>(*dialog, "automaticPackNumber");
        auto *number = find<QSpinBox>(*dialog, "buildPackNumber");
        QVERIFY(!automatic->isChecked());
        QCOMPARE(number->value(), 101);
        find<QWidget>(window, "buildAdvanced")->setProperty("checked", true);
        QTRY_VERIFY(dialog->height() <= window.height() - 48);
        find<QComboBox>(*dialog, "buildTitleId")->setCurrentText("BCES00647");
        QVERIFY(!warning->isVisible());
        find<QComboBox>(*dialog, "buildTitleId")->setCurrentText("BCUS98209");
        QVERIFY(warning->isVisible());
        QTimer::singleShot(0, dialog, [dialog] {
            auto *confirmation = find<QMessageBox>(*dialog, "confirmPackReplacement");
            QVERIFY(confirmation);
            confirmation->reject();
            // QMessageBox on macOS ignores window titles. Check the visible warning on every platform.
            QVERIFY(confirmation->text().contains("is already installed"));
            QVERIFY(confirmation->text().contains("keep a backup"));
#ifndef Q_OS_MACOS
            QCOMPARE(confirmation->windowTitle(), QString("Replace installed pack?"));
#endif
            const auto *cancel = confirmation->defaultButton();
            QVERIFY(cancel);
            QCOMPARE(cancel->text(), QString("Cancel"));
        });
        QTest::mouseClick(find<QPushButton>(*dialog, "startPackBuild"), Qt::LeftButton);
        QCOMPARE(built.count(), 1);
        QVERIFY(dialog->isVisible());
        automatic->setChecked(true);
        QCOMPARE(number->value(), 102);
        QVERIFY(!warning->isVisible());
        find<QLineEdit>(*dialog, "buildPackName")->setText("Pop Quiz");
        auto *output = find<QLineEdit>(*dialog, "buildOutputPath");
        const auto unusedOutput = temp.filePath("no-saved-copy");
        output->setText(unusedOutput);
        find<QCheckBox>(*dialog, "buildSaveCopy")->setChecked(false);
        QVERIFY(!output->isEnabled());
        QTest::mouseClick(find<QPushButton>(*dialog, "startPackBuild"), Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(built.count(), 2, 10000);
        const auto second = controller.lastBuild();
        QCOMPARE(second["number"].toInt(), 102);
        QVERIFY(second["backupPath"].toString().isEmpty());
        QVERIFY(second["path"].toString().isEmpty());
        QVERIFY(!QFileInfo::exists(unusedOutput));
        QVERIFY(QFileInfo::exists(second["installedPath"].toString()));
        QVERIFY(QFileInfo::exists(installedPath));
        QTRY_VERIFY((dialog = find<QDialog>(window, "packResultDialog")) && dialog->isVisible());
        const auto installedOnlyPaths = find<QPlainTextEdit>(*dialog, "packResultPaths")->toPlainText();
        QVERIFY(installedOnlyPaths.startsWith("Game copy\n"));
        QVERIFY(!installedOnlyPaths.contains("Saved copy"));
        auto *manage = find<QPushButton>(*dialog, "manageInstalledPacksFromResult");
        QVERIFY(manage && manage->isVisible());
        QCOMPARE(manage->text(), QString("Manage installed packs…"));
        QTest::mouseClick(manage, Qt::LeftButton);
        QTRY_VERIFY((dialog = find<QDialog>(window, "installedPacksDialog")) && dialog->isVisible());
        auto *installedPacks = find<QTreeWidget>(*dialog, "installedPacksList");
        QVERIFY(installedPacks);
        QTRY_COMPARE(installedPacks->topLevelItemCount(), 2);
        auto *firstPack = installedPacks->topLevelItem(0);
        QCOMPARE(firstPack->text(0), QString("Hollywood: Film/TV"));
        QCOMPARE(firstPack->text(1), QString("101"));
        QVERIFY(firstPack->text(2).contains("en"));
        QCOMPARE(firstPack->text(3), QString("BCUS98209"));
        QCOMPARE(firstPack->text(4), QString("Matches"));
        QCOMPARE(installedPacks->topLevelItem(1)->text(0), QString("Pop Quiz"));
        const auto misplaced = QFileInfo(installedPath).dir().filePath("ENGPACK0104.edat");
        QVERIFY(QFile::copy(installedPath, misplaced));
        auto *refresh = find<QPushButton>(*dialog, "refreshInstalledPacks");
        QVERIFY(refresh);
        QTest::mouseClick(refresh, Qt::LeftButton);
        QTRY_COMPARE(installedPacks->topLevelItemCount(), 3);
        auto *misplacedRow = installedPacks->topLevelItem(1);
        QCOMPARE(misplacedRow->text(1), QString("101"));
        QCOMPARE(misplacedRow->text(4), QString("Issue found"));
        installedPacks->setCurrentItem(misplacedRow);
        auto *verification = find<QLabel>(*dialog, "installedPackVerification");
        QVERIFY(verification && verification->isVisible());
        QVERIFY(verification->text().contains("PACK0101/ENGPACK0101.edat"));
        QVERIFY(QFile::exists(misplaced));
        QVERIFY(QFile::remove(misplaced));
        QTest::mouseClick(refresh, Qt::LeftButton);
        QTRY_COMPARE(installedPacks->topLevelItemCount(), 2);
        firstPack = installedPacks->topLevelItem(0);
        QCOMPARE(firstPack->text(4), QString("Matches"));
        installedPacks->setCurrentItem(firstPack);
        auto *remove = find<QPushButton>(*dialog, "removeInstalledPack");
        QVERIFY(remove && remove->isEnabled());
        QTimer::singleShot(0, dialog, [dialog] {
            auto *confirm = find<QMessageBox>(*dialog, "confirmRemoveInstalledPack");
            QVERIFY(confirm);
            confirm->reject();
        });
        QTest::mouseClick(remove, Qt::LeftButton);
        QCOMPARE(installedPacks->topLevelItemCount(), 2);
        QVERIFY(QFileInfo::exists(installedPath));
        QTimer::singleShot(0, dialog, [dialog] {
            auto *confirm = find<QMessageBox>(*dialog, "confirmRemoveInstalledPack");
            QVERIFY(confirm);
            for (auto *button : confirm->buttons()) {
                if (confirm->buttonRole(button) == QMessageBox::DestructiveRole) {
                    button->click();
                    return;
                }
            }
            confirm->reject();
            QFAIL("The installed pack prompt is missing its remove action");
        });
        QTest::mouseClick(remove, Qt::LeftButton);
        QTRY_COMPARE(installedPacks->topLevelItemCount(), 1);
        QVERIFY(!QFileInfo::exists(installedPath));
        QVERIFY(QFileInfo::exists(builtPath));
        QVERIFY(QFileInfo::exists(second["installedPath"].toString()));
        QVERIFY(find<QPushButton>(*dialog, "restoreRemovedPack")->isEnabled());
        dialog->close();
        QTRY_VERIFY(!find<QDialog>(window, "installedPacksDialog"));
        auto *manageAction = window.findChild<QAction *>("manageInstalledPacks");
        QVERIFY(manageAction);
        manageAction->trigger();
        QTRY_VERIFY((dialog = find<QDialog>(window, "installedPacksDialog")) && dialog->isVisible());
        QTRY_COMPARE(find<QTreeWidget>(*dialog, "installedPacksList")->topLevelItemCount(), 1);
        dialog->close();
        QTRY_VERIFY(!find<QDialog>(window, "installedPacksDialog"));

        // New pack is visible in the header and still guards unsaved work.
        auto *newPack = find<QPushButton>(window, "newPackButton");
        QVERIFY(newPack && newPack->isVisible());
        QCOMPARE(newPack->text(), QString("New pack"));
        QVERIFY(controller.dirty());
        QTimer::singleShot(0, &window, [&window] {
            auto *prompt = window.findChild<QMessageBox *>();
            QVERIFY(prompt);
            for (auto *button : prompt->buttons()) {
                if (prompt->buttonRole(button) == QMessageBox::DestructiveRole) {
                    button->click();
                    return;
                }
            }
            prompt->reject();
            QFAIL("The new-pack prompt is missing its discard action");
        });
        QTest::mouseClick(newPack, Qt::LeftButton);
        QCOMPARE(controller.totalCount(), 0);
        QVERIFY(!controller.dirty());
    }
    void editsQuestionPronunciationDialogAndUpdatesSummary() {
        QSettings().setValue("advancedStudio", true);
        const auto resetMode = qScopeGuard([] { QSettings().remove("advancedStudio"); });
        QSettings().remove("hostVoice");
        const auto cleanup = qScopeGuard([] { QSettings().remove("hostVoice"); });
        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(true, "pl");
        controller.updateCurrent({{"question", QString::fromUtf8("Kto napisał Wiedźmina?")}});
        MainWindow window(controller, localization);
        window.show();

        auto *summary = find<QLabel>(window, "pronounceSummary");
        auto *editBtn = find<QPushButton>(window, "editPronounceButton");
        QVERIFY(summary && editBtn);
        QCOMPARE(summary->text(), QString("Default question pronunciation"));

        QTest::mouseClick(editBtn, Qt::LeftButton);
        QDialog *dialog = nullptr;
        QTRY_VERIFY((dialog = find<QDialog>(window, "questionPronounceDialog")) && dialog->isVisible());

        auto *words = find<QComboBox>(*dialog, "pronounceQuestionWords");
        auto *addWord = find<QPushButton>(*dialog, "pronounceAddWord");
        auto *table = find<QTableWidget>(*dialog, "pronounceRulesTable");
        auto *sayEdit = find<QPlainTextEdit>(*dialog, "pronounceSayEdit");
        auto *saveBtn = find<QPushButton>(*dialog, "pronounceSaveButton");
        QVERIFY(words && addWord && table && sayEdit && saveBtn);
        QVERIFY(words->count() >= 3);
        const int idx = words->findText(QString::fromUtf8("Wiedźmina"));
        QVERIFY(idx >= 0);
        words->setCurrentIndex(idx);
        QTest::mouseClick(addWord, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        table->item(0, 1)->setText(QString::fromUtf8("Wiedź-mina"));
        sayEdit->setPlainText(QString::fromUtf8("Kto napisał Wiedź-mina?"));
        QTest::mouseClick(saveBtn, Qt::LeftButton);
        QTRY_VERIFY(!find<QDialog>(window, "questionPronounceDialog"));

        QCOMPARE(controller.current()["tts_text"].toString(), QString::fromUtf8("Kto napisał Wiedź-mina?"));
        QCOMPARE(controller.current()["pronounce"].toMap().value(QString::fromUtf8("Wiedźmina")).toString(),
                 QString::fromUtf8("Wiedź-mina"));
        QVERIFY(summary->text().contains("1"));

        controller.undo();
        QVERIFY(controller.current()["pronounce"].toMap().isEmpty());
        QCOMPARE(summary->text(), QString("Default question pronunciation"));
        controller.redo();
        QCOMPARE(controller.current()["pronounce"].toMap().value(QString::fromUtf8("Wiedźmina")).toString(),
                 QString::fromUtf8("Wiedź-mina"));
    }
    void opensHostVoiceDialogAcrossTabsWithMockToolkit() {
        QSettings().setValue("advancedStudio", true);
        const auto resetMode = qScopeGuard([] { QSettings().remove("advancedStudio"); });
        QSettings().remove("hostVoice");
        const auto cleanup = qScopeGuard([] { QSettings().remove("hostVoice"); });

        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QDir tk(temp.filePath("BuzzToolkit"));
        QVERIFY(QDir().mkpath(tk.filePath("voice_trainer")));
        QVERIFY(QDir().mkpath(tk.filePath("voice_models/buzz_host_POL/t3_lora")));
        QVERIFY(QDir().mkpath(tk.filePath("pronunciation")));
        const auto writeText = [](const QString &path, const QByteArray &content) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(content) == content.size();
        };
        QVERIFY(writeText(tk.filePath("buzz_voice.py"), "# mock\n"));
        QVERIFY(writeText(tk.filePath("voice_trainer/__init__.py"), ""));
        QVERIFY(writeText(tk.filePath("voice_trainer/run.py"), "print('ok')\n"));
        QVERIFY(writeText(tk.filePath("buzz_pronounce.py"),
                          "import os\n"
                          "ROOT = os.path.dirname(os.path.abspath(__file__))\n"
                          "FOLDER = os.path.join(ROOT, 'pronunciation')\n"
                          "ISO = {'POL': 'pl', 'GBR': 'en', 'GRC': 'el'}\n"
                          "_CACHE = {}\n"
                          "def path_for(code): return os.path.join(FOLDER, code.upper() + '.txt')\n"
                          "class Rules:\n"
                          "    words, letters, numbers, problems = {}, {}, False, []\n"
                          "    def apply_words(self, t): return t.replace('2024', 'dwa tysiące')\n"
                          "    def apply_letters(self, t): return t\n"
                          "    def numbers_on(self, iso): return False\n"
                          "    def count(self): return 1\n"
                          "def rules(iso): return Rules()\n"));
        QVERIFY(writeText(tk.filePath("buzz_numbers.py"), "def spell_numbers(t, iso): return t\n"));
        QVERIFY(writeText(tk.filePath("buzz_respell.py"),
                          "RESPELL = {'cs': 'pl', 'hr': 'pl'}\n"
                          "def respell(t, iso): return t\n"
                          "def prepare(t, iso): return t.replace('2024', 'dwa tysiące'), iso\n"));
        {
            QFile ref(tk.filePath("voice_models/buzz_host_POL/reference.wav"));
            QVERIFY(ref.open(QIODevice::WriteOnly));
            QByteArray wav(44 + 32, '\0');
            wav.replace(0, 4, "RIFF");
            wav.replace(8, 4, "WAVE");
            QVERIFY(ref.write(wav) == wav.size());
        }
        QVERIFY(writeText(tk.filePath("voice_models/buzz_host_POL/s3gen_flow.pt"), "stub"));
        QVERIFY(writeText(tk.filePath("voice_models/buzz_host_POL/info.json"), "{\"lang\": \"POL\"}"));
        QVERIFY(writeText(tk.filePath("pronunciation/POL.txt"), "numbers = digits\n[words]\n2024 = dwa tysiące\n"));

        studio::hostVoice::setToolkitDir(tk.path());
        const auto py = studio::hostVoice::anyPython(tk.path());
        if (!py.isEmpty()) {
            QVERIFY(studio::hostVoice::trustPair(tk.path(), py));
            studio::hostVoice::setConfiguredPython(py);
        }

        Localization localization(nullptr, "en");
        StudioController controller;
        controller.newProject(true, "pl");
        MainWindow window(controller, localization);
        window.show();

        window.openTts();
        QDialog *tts = nullptr;
        QTRY_VERIFY((tts = find<QDialog>(window, "ttsDialog")) && tts->isVisible());
        auto *ttsHostVoice = find<QPushButton>(*tts, "ttsHostVoiceButton");
        QVERIFY(ttsHostVoice);
        QTest::mouseClick(ttsHostVoice, Qt::LeftButton);

        QDialog *dialog = nullptr;
        QTRY_VERIFY((dialog = find<QDialog>(window, "hostVoiceDialog")) && dialog->isVisible());
        auto *tabs = find<QTabWidget>(*dialog, "hostVoiceTabs");
        auto *modelCombo = find<QComboBox>(*dialog, "hostVoiceModelCombo");
        auto *pronEdit = find<QPlainTextEdit>(*dialog, "hostVoicePronEdit");
        auto *sayWord = find<QLineEdit>(*dialog, "hostVoiceSayWord");
        auto *sayShow = find<QPushButton>(*dialog, "hostVoiceSayShow");
        auto *sayPrepared = find<QLabel>(*dialog, "hostVoiceSayPrepared");
        auto *trainStart = find<QPushButton>(*dialog, "hostVoiceTrainStart");
        auto *reportBtn = find<QPushButton>(*dialog, "hostVoiceReportButton");
        QVERIFY(tabs && modelCombo && pronEdit && sayWord && sayShow && sayPrepared && trainStart && reportBtn);
        QCOMPARE(tabs->count(), 3);

        if (!py.isEmpty()) {
            QTRY_VERIFY_WITH_TIMEOUT(modelCombo->count() >= 1, 5000);
            QVERIFY(modelCombo->currentText().contains("buzz_host_POL"));
            QTRY_VERIFY_WITH_TIMEOUT(pronEdit->toPlainText().contains("2024 = dwa tysi"), 5000);

            tabs->setCurrentIndex(1);
            sayWord->setText("2024");
            QVERIFY(sayShow->isEnabled());
            QTest::mouseClick(sayShow, Qt::LeftButton);
            QTRY_VERIFY_WITH_TIMEOUT(sayPrepared->text().contains("dwa tysi"), 5000);
        }

        tabs->setCurrentIndex(2);
        QCOMPARE(find<QLineEdit>(*dialog, "hostVoiceTrainName")->text(), QString("buzz_host_POL"));
        dialog->reject();
        QTRY_VERIFY(!find<QDialog>(window, "hostVoiceDialog"));
        QVERIFY(!controller.busy());
    }
};
QTEST_MAIN(UiTest)
#include "ui_test.moc"
