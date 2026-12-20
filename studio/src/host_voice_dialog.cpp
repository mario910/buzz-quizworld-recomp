#include "host_voice_dialog.h"
#include "controller.h"
#include "host_voice.h"
#include "media_preview.h"
#include "media_tools.h"
#include "pronounce_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <atomic>
#include <memory>

namespace studio {
namespace {

QString HV(const char *text) { return QCoreApplication::translate("HostVoice", text); }
QString M(const char *text) { return QCoreApplication::translate("Main", text); }

class HostVoiceDialog final : public QDialog {
  public:
    using QDialog::QDialog;
    std::function<bool()> onCloseAttempt;
    void reject() override {
        if (onCloseAttempt && !onCloseAttempt())
            return;
        QDialog::reject();
    }
};

QLabel *mutedLabel(const QString &text = {}) {
    auto *l = new QLabel(text);
    l->setObjectName(QStringLiteral("muted"));
    l->setWordWrap(true);
    return l;
}

} // namespace

QDialog *createHostVoiceDialog(StudioController &studio, QWidget *parent, int initialTab,
                               const std::function<void()> &onEditQuestionPronunciation) {
    auto *dialog = new HostVoiceDialog(parent);
    dialog->setObjectName(QStringLiteral("hostVoiceDialog"));
    dialog->setWindowTitle(HV("Głos hosta — BuzzToolkit (Chatterbox / Trening / Wymowa)"));
    dialog->setMinimumSize(780, 680);

    auto *root = new QVBoxLayout(dialog);
    root->setSpacing(10);

    // --- Top Environment & Language Group ---
    auto *envGroup = new QGroupBox(HV("Środowisko BuzzToolkit i sprzęt"));
    auto *envForm = new QFormLayout(envGroup);
    envForm->setSpacing(8);

    auto *toolkitEdit = new QLineEdit(hostVoice::toolkitDir());
    toolkitEdit->setObjectName(QStringLiteral("hostVoiceToolkit"));
    toolkitEdit->setPlaceholderText(HV("Wybierz folder BuzzToolkit (zawierający buzz_voice.py)"));
    auto *browseToolkit = new QPushButton(HV("Wybierz folder…"));
    browseToolkit->setObjectName(QStringLiteral("hostVoiceBrowseToolkit"));
    auto *tkRow = new QHBoxLayout;
    tkRow->addWidget(toolkitEdit, 1);
    tkRow->addWidget(browseToolkit);
    envForm->addRow(HV("Folder BuzzToolkit"), tkRow);

    auto *pythonEdit = new QLineEdit(hostVoice::configuredPython(toolkitEdit->text()));
    pythonEdit->setObjectName(QStringLiteral("hostVoicePython"));
    pythonEdit->setPlaceholderText(HV("Interpreter Python z tools/clone_venv lub tools/clone_venv_amd"));
    auto *choosePython = new QPushButton(HV("Wybierz Python…"));
    choosePython->setObjectName(QStringLiteral("hostVoiceChoosePython"));
    auto *pyRow = new QHBoxLayout;
    pyRow->addWidget(pythonEdit, 1);
    pyRow->addWidget(choosePython);
    auto *trust = new QPushButton(QStringLiteral("Trust BuzzToolkit…"));
    trust->setObjectName("hostVoiceTrust");
    pyRow->addWidget(trust);
    envForm->addRow(QStringLiteral("Python"), pyRow);

    const auto gpu = hostVoice::detectGpu();
    auto *gpuLabel = mutedLabel(HV("Wykryto sprzęt: %1").arg(gpu.summary));
    gpuLabel->setObjectName(QStringLiteral("hostVoiceGpuLabel"));
    auto *testGpuBtn = new QPushButton(HV("Testuj GPU"));
    testGpuBtn->setObjectName(QStringLiteral("hostVoiceTestGpu"));
    auto *setupAmdBtn = new QPushButton(HV("Konfiguruj AMD ROCm…"));
    setupAmdBtn->setObjectName(QStringLiteral("hostVoiceSetupAmd"));
#ifdef Q_OS_WIN
    setupAmdBtn->setVisible(gpu.hasAmd);
#else
    setupAmdBtn->setVisible(false);
#endif
    auto *gpuRow = new QHBoxLayout;
    gpuRow->addWidget(gpuLabel, 1);
    gpuRow->addWidget(testGpuBtn);
    gpuRow->addWidget(setupAmdBtn);
    envForm->addRow(QStringLiteral("GPU / AMD"), gpuRow);

    auto *languageCombo = new QComboBox;
    languageCombo->setObjectName(QStringLiteral("hostVoiceLanguage"));
    for (const auto &choice : studio.editingLanguageOptions()) {
        const auto item = choice.toMap();
        const auto code = item.value(QStringLiteral("code")).toString();
        languageCombo->addItem(QStringLiteral("%1 [%2]").arg(item.value(QStringLiteral("name")).toString(),
                                                              hostVoice::packLanguageCode(code)),
                               code);
    }
    languageCombo->setCurrentIndex(std::max(0, languageCombo->findData(studio.packLanguage())));
    envForm->addRow(M("Język pytań"), languageCombo);
    root->addWidget(envGroup);

    // --- Tabs ---
    auto *tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("hostVoiceTabs"));
    root->addWidget(tabs, 1);

    // ==================== TAB 0: Voice & Generate ====================
    auto *genTab = new QWidget;
    genTab->setObjectName(QStringLiteral("hostVoiceGenerateTab"));
    auto *genLayout = new QVBoxLayout(genTab);
    auto *genForm = new QFormLayout;
    genForm->setSpacing(8);
    genLayout->addLayout(genForm);

    auto *modelCombo = new QComboBox;
    modelCombo->setObjectName(QStringLiteral("hostVoiceModelCombo"));
    auto *refreshModelsBtn = new QPushButton(HV("Odśwież"));
    refreshModelsBtn->setObjectName(QStringLiteral("hostVoiceRefreshModels"));
    auto *browseRefBtn = new QPushButton(HV("Własny WAV…"));
    browseRefBtn->setObjectName(QStringLiteral("hostVoiceBrowseRef"));
    auto *modelRow = new QHBoxLayout;
    modelRow->addWidget(modelCombo, 1);
    modelRow->addWidget(refreshModelsBtn);
    modelRow->addWidget(browseRefBtn);
    genForm->addRow(HV("Model głosu"), modelRow);

    auto *refEdit = new QLineEdit;
    refEdit->setObjectName(QStringLiteral("hostVoiceReference"));
    refEdit->setReadOnly(true);
    genForm->addRow(HV("Plik referencyjny"), refEdit);

    auto *workDirEdit = new QLineEdit;
    workDirEdit->setObjectName(QStringLiteral("hostVoiceWorkDir"));
    workDirEdit->setPlaceholderText(HV("Ścieżka robocza treningu głosu hosta (klipy, cechy, checkpointy)"));
    auto *browseWorkBtn = new QPushButton(HV("Wybierz folder…"));
    browseWorkBtn->setObjectName(QStringLiteral("hostVoiceBrowseWorkDir"));
    auto *workRow = new QHBoxLayout;
    workRow->addWidget(workDirEdit, 1);
    workRow->addWidget(browseWorkBtn);
    genForm->addRow(HV("Ścieżka treningu hosta"), workRow);

    auto *deviceCombo = new QComboBox;
    deviceCombo->setObjectName(QStringLiteral("hostVoiceDevice"));
    deviceCombo->addItem(HV("Automatycznie (GPU jeśli dostępne)"), QStringLiteral("auto"));
    deviceCombo->addItem(HV("GPU (CUDA / AMD ROCm)"), QStringLiteral("cuda"));
    deviceCombo->addItem(HV("Procesor (CPU)"), QStringLiteral("cpu"));
    auto *noMiopenCheck = new QCheckBox(HV("AMD: pomiń kernele MIOpen (--no-miopen)"));
    noMiopenCheck->setObjectName(QStringLiteral("hostVoiceNoMiopen"));
    auto *devRow = new QHBoxLayout;
    devRow->addWidget(deviceCombo, 1);
    devRow->addWidget(noMiopenCheck);
    genForm->addRow(HV("Urządzenie"), devRow);

    auto *verifyCheck = new QCheckBox(HV("Weryfikuj wymowę przez Whisper (maks. 4 próby)"));
    verifyCheck->setObjectName(QStringLiteral("hostVoiceVerify"));
    verifyCheck->setChecked(true);
    auto *masterCheck = new QCheckBox(HV("Masteruj do poziomu gry (-13.5 LUFS, 48 kHz)"));
    masterCheck->setObjectName(QStringLiteral("hostVoiceMaster"));
    masterCheck->setChecked(true);
    auto *optRow = new QHBoxLayout;
    optRow->addWidget(verifyCheck);
    optRow->addWidget(masterCheck);
    genForm->addRow(HV("Jakość dźwięku"), optRow);

    // Voice style: Chatterbox's own settings. Saved with the language profile.
    auto *styleBox = new QGroupBox(HV("Styl głosu"));
    styleBox->setObjectName(QStringLiteral("hostVoiceStyle"));
    auto *styleForm = new QFormLayout(styleBox);
    const auto spin = [](const char *name, double min, double max, double step, int decimals) {
        auto *s = new QDoubleSpinBox;
        s->setObjectName(QString::fromLatin1(name));
        s->setRange(min, max);
        s->setSingleStep(step);
        s->setDecimals(decimals);
        return s;
    };
    auto *exaggerationSpin = spin("hostVoiceExaggeration", 0.25, 2.0, 0.05, 2);
    exaggerationSpin->setToolTip(HV("Więcej = żywsza, bardziej emocjonalna intonacja. Domyślnie 0,50."));
    styleForm->addRow(HV("Ekspresja"), exaggerationSpin);
    auto *cfgSpin = spin("hostVoiceCfg", 0.0, 1.0, 0.05, 2);
    cfgSpin->setToolTip(HV("Mniej = wolniejsze, swobodniejsze tempo; więcej = szybsze i ściślej według tekstu. Domyślnie 0,50."));
    styleForm->addRow(HV("Tempo i dykcja"), cfgSpin);
    auto *temperatureSpin = spin("hostVoiceTemperature", 0.05, 2.0, 0.05, 2);
    temperatureSpin->setToolTip(HV("Mniej = spokojniej i powtarzalnie; więcej = większe różnice między próbami. Domyślnie 0,80."));
    styleForm->addRow(HV("Zmienność"), temperatureSpin);
    auto *styleDefaults = new QPushButton(HV("Przywróć domyślne"));
    styleDefaults->setObjectName(QStringLiteral("hostVoiceStyleDefaults"));
    styleForm->addRow(QString(), styleDefaults);
    const auto showStyle = [=](const hostVoice::HostVoiceSettings &s) {
        exaggerationSpin->setValue(s.exaggeration);
        cfgSpin->setValue(s.cfg);
        temperatureSpin->setValue(s.temperature);
    };
    showStyle({});
    QObject::connect(styleDefaults, &QPushButton::clicked, dialog, [=] { showStyle({}); });
    genLayout->addWidget(styleBox);

    auto *qBox = new QGroupBox(HV("Aktywne pytanie i wymowa pytania"));
    auto *qBoxLayout = new QVBoxLayout(qBox);
    auto *qPreviewLabel = mutedLabel();
    qPreviewLabel->setObjectName(QStringLiteral("hostVoiceGenPreview"));
    qPreviewLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    qBoxLayout->addWidget(qPreviewLabel);
    auto *editQuestionPronBtn = new QPushButton(HV("Edytuj wymowę tego pytania (słowa / pełny tekst)…"));
    editQuestionPronBtn->setObjectName(QStringLiteral("hostVoiceEditQuestionPron"));
    qBoxLayout->addWidget(editQuestionPronBtn, 0, Qt::AlignLeft);
    genLayout->addWidget(qBox);

    auto *genActions = new QGridLayout;
    auto *saveProfileBtn = new QPushButton(HV("Zapisz ustawienia języka"));
    saveProfileBtn->setObjectName(QStringLiteral("hostVoiceSaveProfile"));
    auto *previewBtn = new QPushButton(HV("Odsłuchaj próbkę"));
    previewBtn->setObjectName(QStringLiteral("hostVoicePreview"));
    auto *generateBtn = new QPushButton(HV("Generuj dla pytania"));
    generateBtn->setObjectName(QStringLiteral("hostVoiceGenerate"));
    auto *batchBtn = new QPushButton(HV("Uzupełnij brakującego lektora (%1)").arg(0));
    batchBtn->setObjectName(QStringLiteral("hostVoiceBatch"));
    batchBtn->setProperty("primary", true);
    genActions->addWidget(saveProfileBtn, 0, 0);
    genActions->addWidget(previewBtn, 0, 1);
    genActions->addWidget(generateBtn, 1, 0);
    genActions->addWidget(batchBtn, 1, 1);
    genLayout->addLayout(genActions);
    genLayout->addStretch();
    tabs->addTab(genTab, HV("Głos i generowanie"));

    // ==================== TAB 1: Pronunciation & Word Tester ====================
    auto *pronTab = new QWidget;
    pronTab->setObjectName(QStringLiteral("hostVoicePronounceTab"));
    auto *pronLayout = new QVBoxLayout(pronTab);

    auto *pronHeader = new QHBoxLayout;
    auto *pronPathLabel = mutedLabel();
    pronPathLabel->setObjectName(QStringLiteral("hostVoicePronStatus"));
    auto *pronSaveBtn = new QPushButton(HV("Zapisz listę"));
    pronSaveBtn->setObjectName(QStringLiteral("hostVoicePronSave"));
    pronSaveBtn->setProperty("primary", true);
    auto *pronReloadBtn = new QPushButton(HV("Odśwież"));
    pronReloadBtn->setObjectName(QStringLiteral("hostVoicePronReload"));
    auto *pronExternalBtn = new QPushButton(HV("Otwórz w edytorze…"));
    pronExternalBtn->setObjectName(QStringLiteral("hostVoicePronExternal"));
    pronHeader->addWidget(pronPathLabel, 1);
    pronHeader->addWidget(pronReloadBtn);
    pronHeader->addWidget(pronExternalBtn);
    pronHeader->addWidget(pronSaveBtn);
    pronLayout->addLayout(pronHeader);

    auto *pronEdit = new QPlainTextEdit;
    pronEdit->setObjectName(QStringLiteral("hostVoicePronEdit"));
    pronEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    pronEdit->setMinimumHeight(180);
    pronLayout->addWidget(pronEdit, 1);

    auto *sayGroup = new QGroupBox(HV("Test konkretnego słowa lub frazy (voice_trainer.say)"));
    auto *sayLayout = new QVBoxLayout(sayGroup);
    auto *sayInputRow = new QHBoxLayout;
    auto *sayWordEdit = new QLineEdit;
    sayWordEdit->setObjectName(QStringLiteral("hostVoiceSayWord"));
    sayWordEdit->setPlaceholderText(HV("Wpisz słowo, liczbę lub frazę do przetestowania…"));
    auto *sayShowBtn = new QPushButton(HV("Pokaż zapis"));
    sayShowBtn->setObjectName(QStringLiteral("hostVoiceSayShow"));
    auto *sayRealCheck = new QCheckBox(HV("Pokaż prawdziwe klipy hosta"));
    sayRealCheck->setObjectName(QStringLiteral("hostVoiceSayReal"));
    sayRealCheck->setChecked(true);
    auto *sayRunBtn = new QPushButton(HV("Wymów (3 próby)"));
    sayRunBtn->setObjectName(QStringLiteral("hostVoiceSayRun"));
    sayInputRow->addWidget(sayWordEdit, 1);
    sayInputRow->addWidget(sayShowBtn);
    sayInputRow->addWidget(sayRealCheck);
    sayInputRow->addWidget(sayRunBtn);
    sayLayout->addLayout(sayInputRow);

    auto *sayPreparedLabel = mutedLabel();
    sayPreparedLabel->setObjectName(QStringLiteral("hostVoiceSayPrepared"));
    sayPreparedLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sayLayout->addWidget(sayPreparedLabel);

    auto *sayResults = new QListWidget;
    sayResults->setObjectName(QStringLiteral("hostVoiceSayResults"));
    sayResults->setMaximumHeight(110);
    sayLayout->addWidget(sayResults);

    auto *sayBtnRow = new QHBoxLayout;
    auto *sayPlayBtn = new QPushButton(HV("Odtwórz zaznaczone"));
    sayPlayBtn->setObjectName(QStringLiteral("hostVoiceSayPlay"));
    sayPlayBtn->setEnabled(false);
    auto *sayOpenDirBtn = new QPushButton(HV("Otwórz folder wyników"));
    sayOpenDirBtn->setObjectName(QStringLiteral("hostVoiceSayOpenDir"));
    sayOpenDirBtn->setEnabled(false);
    sayBtnRow->addWidget(sayPlayBtn);
    sayBtnRow->addWidget(sayOpenDirBtn);
    sayBtnRow->addStretch();
    sayLayout->addLayout(sayBtnRow);
    pronLayout->addWidget(sayGroup);
    tabs->addTab(pronTab, HV("Wymowa i test słów"));

    // ==================== TAB 2: Voice Trainer ====================
    auto *trainTab = new QWidget;
    trainTab->setObjectName(QStringLiteral("hostVoiceTrainTab"));
    auto *trainLayout = new QVBoxLayout(trainTab);
    auto *trainForm = new QFormLayout;
    trainForm->setSpacing(8);
    trainLayout->addLayout(trainForm);

    auto *discEdit = new QLineEdit(hostVoice::defaultDiscDir(languageCombo->currentData().toString()));
    discEdit->setObjectName(QStringLiteral("hostVoiceDiscDir"));
    discEdit->setPlaceholderText(HV("Folder rozpakowanej płyty PS3 (zawierający PS3_GAME)"));
    auto *browseDiscBtn = new QPushButton(HV("Wybierz płytę…"));
    browseDiscBtn->setObjectName(QStringLiteral("hostVoiceBrowseDisc"));
    auto *discRow = new QHBoxLayout;
    discRow->addWidget(discEdit, 1);
    discRow->addWidget(browseDiscBtn);
    trainForm->addRow(HV("Płyta gry (--disc)"), discRow);

    auto *trainWorkEdit = new QLineEdit;
    trainWorkEdit->setObjectName(QStringLiteral("hostVoiceTrainWork"));
    auto *browseTrainWorkBtn = new QPushButton(HV("Wybierz folder…"));
    auto *trainWorkRow = new QHBoxLayout;
    trainWorkRow->addWidget(trainWorkEdit, 1);
    trainWorkRow->addWidget(browseTrainWorkBtn);
    trainForm->addRow(HV("Ścieżka treningu (--work)"), trainWorkRow);

    auto *trainNameEdit = new QLineEdit;
    trainNameEdit->setObjectName(QStringLiteral("hostVoiceTrainName"));
    auto *presetCombo = new QComboBox;
    presetCombo->setObjectName(QStringLiteral("hostVoiceTrainPreset"));
    presetCombo->addItem(HV("Podgląd (~500 klipów + szacowany czas)"), QStringLiteral("preview"));
    presetCombo->addItem(HV("Standardowy (1500 głos + 500 dykcja)"), QStringLiteral("standard"));
    presetCombo->addItem(HV("Najlepszy (4000 głos + 1000 dykcja)"), QStringLiteral("best"));
    presetCombo->setCurrentIndex(1);
    auto *namePresetRow = new QHBoxLayout;
    namePresetRow->addWidget(trainNameEdit, 1);
    namePresetRow->addWidget(presetCombo, 1);
    trainForm->addRow(HV("Nazwa modelu i tryb"), namePresetRow);

    auto *packsList = new QListWidget;
    packsList->setObjectName(QStringLiteral("hostVoicePacksList"));
    packsList->setMaximumHeight(64);
    auto *addPackBtn = new QPushButton(HV("Dodaj DLC .DAT/.PAK…"));
    auto *removePackBtn = new QPushButton(HV("Usuń"));
    auto *packBtns = new QVBoxLayout;
    packBtns->addWidget(addPackBtn);
    packBtns->addWidget(removePackBtn);
    packBtns->addStretch();
    auto *packsRow = new QHBoxLayout;
    packsRow->addWidget(packsList, 1);
    packsRow->addLayout(packBtns);
    trainForm->addRow(HV("Paczki DLC (--pack)"), packsRow);

    auto *retextCheck = new QCheckBox(HV("Przelicz tylko tekst po zmianie listy wymowy (--retext)"));
    retextCheck->setObjectName(QStringLiteral("hostVoiceTrainRetext"));
    auto *retrainS3Check = new QCheckBox(HV("Trenuj głos od nowa (--retrain-s3gen)"));
    retrainS3Check->setObjectName(QStringLiteral("hostVoiceTrainS3gen"));
    auto *retrainT3Check = new QCheckBox(HV("Trenuj dykcję od nowa (--retrain-t3)"));
    retrainT3Check->setObjectName(QStringLiteral("hostVoiceTrainT3"));
    auto *flagsRow = new QHBoxLayout;
    flagsRow->addWidget(retextCheck);
    flagsRow->addWidget(retrainS3Check);
    flagsRow->addWidget(retrainT3Check);
    trainLayout->addLayout(flagsRow);

    auto *trainBtns = new QHBoxLayout;
    auto *trainStartBtn = new QPushButton(HV("Rozpocznij trening głosu"));
    trainStartBtn->setObjectName(QStringLiteral("hostVoiceTrainStart"));
    trainStartBtn->setProperty("primary", true);
    auto *reportBtn = new QPushButton(HV("Raport głosu (VOICE_REPORT)…"));
    reportBtn->setObjectName(QStringLiteral("hostVoiceReportButton"));
    trainBtns->addWidget(trainStartBtn);
    trainBtns->addWidget(reportBtn);
    trainBtns->addStretch();
    trainLayout->addLayout(trainBtns);

    auto *logEdit = new QPlainTextEdit;
    logEdit->setObjectName(QStringLiteral("hostVoiceLog"));
    logEdit->setReadOnly(true);
    logEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    logEdit->setPlaceholderText(HV("Logi treningu głosu, testu GPU i konfiguracji AMD ROCm pojawią się tutaj…"));
    trainLayout->addWidget(logEdit, 1);
    tabs->addTab(trainTab, HV("Trening głosu (voice_trainer)"));

    if (initialTab >= 0 && initialTab < tabs->count())
        tabs->setCurrentIndex(initialTab);

    // --- Shared Status, Progress & Close/Cancel ---
    auto *statusLabel = mutedLabel();
    statusLabel->setObjectName(QStringLiteral("hostVoiceStatus"));
    root->addWidget(statusLabel);

    auto *progressBar = new QProgressBar;
    progressBar->setObjectName(QStringLiteral("hostVoiceProgress"));
    progressBar->hide();
    root->addWidget(progressBar);

    auto *bottomButtons = new QDialogButtonBox;
    auto *closeBtn = bottomButtons->addButton(M("Zamknij"), QDialogButtonBox::RejectRole);
    auto *cancelBtn = bottomButtons->addButton(M("Anuluj"), QDialogButtonBox::ActionRole);
    cancelBtn->hide();
    root->addWidget(bottomButtons);

    // --- State ---
    const auto catalog = std::make_shared<hostVoice::LanguageCatalog>();
    const auto missingCount = std::make_shared<int>(0);
    const auto localWork = std::make_shared<bool>(false);
    const auto synthWork = std::make_shared<bool>(false);
    const auto cancelToken = std::make_shared<std::atomic_bool>(false);
    const auto pronPath = std::make_shared<QString>();
    const auto sayLastDir = std::make_shared<QString>();
    const auto previewSeq = std::make_shared<int>(0);

    const auto currentLang = [languageCombo] { return languageCombo->currentData().toString(); };

    const auto currentSettings = [=] {
        hostVoice::HostVoiceSettings s;
        const int idx = modelCombo->currentIndex();
        if (idx >= 0) {
            const auto data = modelCombo->itemData(idx).toMap();
            s.modelId = data.value(QStringLiteral("id")).toString();
            s.modelDir = data.value(QStringLiteral("modelDir")).toString();
        }
        s.reference = refEdit->text().trimmed();
        s.workDir = workDirEdit->text().trimmed();
        s.device = deviceCombo->currentData().toString();
        s.verify = verifyCheck->isChecked();
        s.master = masterCheck->isChecked();
        s.noMiopen = noMiopenCheck->isChecked();
        s.exaggeration = exaggerationSpin->value();
        s.cfg = cfgSpin->value();
        s.temperature = temperatureSpin->value();
        return s;
    };

    const auto persistCurrentSettings = [=] {
        hostVoice::setToolkitDir(toolkitEdit->text());
        hostVoice::setConfiguredPython(pythonEdit->text());
        hostVoice::setSavedDiscDir(discEdit->text());
        hostVoice::saveProfile(currentLang(), currentSettings());
    };

    const auto updateUiState = [=, &studio] {
        const bool busy = *localWork || *synthWork;
        const bool hasTk = hostVoice::isValidToolkitDir(toolkitEdit->text().trimmed());
        const bool hasPy = QFileInfo(pythonEdit->text().trimmed()).isExecutable();
        const auto s = currentSettings();
        const bool ready = !busy && hasTk && hasPy && s.ready();

        for (auto *w : QList<QWidget *>{toolkitEdit, browseToolkit, pythonEdit, choosePython, languageCombo,
                                       modelCombo, refreshModelsBtn, browseRefBtn, workDirEdit, browseWorkBtn,
                                       deviceCombo, noMiopenCheck, verifyCheck, masterCheck, styleBox,
                                       pronEdit, pronReloadBtn, sayWordEdit, sayRealCheck,
                                       discEdit, browseDiscBtn, trainWorkEdit, browseTrainWorkBtn,
                                       trainNameEdit, presetCombo, packsList, addPackBtn, removePackBtn,
                                       retextCheck, retrainS3Check, retrainT3Check})
            w->setEnabled(!busy);

        trust->setEnabled(!busy && hasTk);
        testGpuBtn->setEnabled(!busy && hasTk && hasPy);
        setupAmdBtn->setEnabled(!busy && hasTk);
        editQuestionPronBtn->setEnabled(!busy && bool(studio.hostVoiceQuestion(currentLang())));
        saveProfileBtn->setEnabled(!busy);
        previewBtn->setEnabled(ready && bool(studio.hostVoiceQuestion(currentLang())));
        generateBtn->setEnabled(ready && bool(studio.hostVoiceQuestion(currentLang())));
        batchBtn->setEnabled(ready && *missingCount > 0);
        batchBtn->setText(HV("Uzupełnij brakującego lektora (%1)").arg(*missingCount));

        pronSaveBtn->setEnabled(!busy && hasTk);
        pronExternalBtn->setEnabled(!busy && !pronPath->isEmpty());
        const bool hasSayText = !sayWordEdit->text().trimmed().isEmpty();
        sayShowBtn->setEnabled(!busy && hasTk && hasSayText);
        sayRunBtn->setEnabled(ready && hasSayText);
        sayPlayBtn->setEnabled(!busy && sayResults->currentItem() != nullptr);
        sayOpenDirBtn->setEnabled(!busy && !sayLastDir->isEmpty());

        trainStartBtn->setEnabled(!busy && hasTk && hasPy && !discEdit->text().trimmed().isEmpty() &&
                                  !workDirEdit->text().trimmed().isEmpty() && !trainNameEdit->text().trimmed().isEmpty());
        reportBtn->setEnabled(!busy && hasTk && !s.modelDir.isEmpty());

        cancelBtn->setVisible(busy);
        closeBtn->setVisible(!busy);
    };

    const auto appendLog = [logEdit](const QString &chunk) {
        logEdit->moveCursor(QTextCursor::End);
        logEdit->insertPlainText(chunk);
        logEdit->moveCursor(QTextCursor::End);
    };

    const auto refreshQuestionPreview = [=, &studio] {
        const auto lang = currentLang();
        const auto q = studio.hostVoiceQuestion(lang);
        if (!q) {
            qPreviewLabel->setText(HV("Wybierz pytanie w edytorze, aby zobaczyć tekst wymowy."));
            return;
        }
        const auto rulesCount = q->pronounce.size();
        const auto baseSummary = HV("Pytanie: %1\nZastąpienie pełnego tekstu: %2 · Reguły słów: %3")
                                     .arg(q->text,
                                          q->ttsText.trimmed().isEmpty() ? HV("(brak)") : q->ttsText.trimmed())
                                     .arg(rulesCount);
        const auto tk = toolkitEdit->text().trimmed();
        if (!hostVoice::isValidToolkitDir(tk)) {
            qPreviewLabel->setText(baseSummary);
            return;
        }
        const int seq = ++(*previewSeq);
        auto *watcher = new QFutureWatcher<hostVoice::PronunciationPreview>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto res = watcher->result();
            watcher->deleteLater();
            if (seq != *previewSeq)
                return;
            if (!res.error.isEmpty()) {
                qPreviewLabel->setText(baseSummary + QStringLiteral("\n") + res.error);
                return;
            }
            qPreviewLabel->setText(baseSummary + QStringLiteral("\n") +
                                   HV("Do głosu (%1 · liczby: %2): %3").arg(res.ttsTag, res.numbers, res.prepared));
        });
        watcher->setFuture(QtConcurrent::run([tk, lang, text = q->text, pron = q->pronounce, say = q->ttsText] {
            return hostVoice::previewPronunciation(tk, lang, text, pron, say);
        }));
    };

    const auto loadPronFile = [=] {
        const auto tk = toolkitEdit->text().trimmed();
        const auto lang = currentLang();
        if (!hostVoice::isValidToolkitDir(tk)) {
            pronPath->clear();
            pronPathLabel->setText(HV("Wskaż folder BuzzToolkit, aby edytować listę wymowy."));
            pronEdit->clear();
            return;
        }
        auto *watcher = new QFutureWatcher<hostVoice::PronunciationFile>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto file = watcher->result();
            watcher->deleteLater();
            if (!file.error.isEmpty()) {
                pronPath->clear();
                pronPathLabel->setText(file.error);
                return;
            }
            *pronPath = file.path;
            {
                const QSignalBlocker block(pronEdit);
                pronEdit->setPlainText(file.text);
                pronEdit->document()->setModified(false);
            }
            auto msg = HV("%1 · wpisy: %2 · liczby: %3").arg(QDir::toNativeSeparators(file.path)).arg(file.count).arg(file.numbers);
            if (!file.problems.isEmpty())
                msg += QStringLiteral("\n") + HV("Błędy składni: %1").arg(file.problems.join(QStringLiteral("; ")));
            pronPathLabel->setText(msg);
            updateUiState();
        });
        watcher->setFuture(QtConcurrent::run([tk, lang] { return hostVoice::loadPronunciationFile(tk, lang); }));
    };

    const auto reloadLanguageCatalog = [=, &studio] {
        const auto lang = currentLang();
        const auto tk = toolkitEdit->text().trimmed();
        *missingCount = studio.missingNarrationCount(lang);
        const auto saved = hostVoice::savedProfile(lang);
        {
            const QSignalBlocker b1(deviceCombo), b2(noMiopenCheck), b3(verifyCheck), b4(masterCheck);
            deviceCombo->setCurrentIndex(std::max(0, deviceCombo->findData(saved.device)));
            noMiopenCheck->setChecked(saved.noMiopen);
            verifyCheck->setChecked(saved.verify);
            masterCheck->setChecked(saved.master);
        }
        showStyle(saved);
        if (discEdit->text().trimmed().isEmpty())
            discEdit->setText(hostVoice::defaultDiscDir(lang));
        trainNameEdit->setText(QStringLiteral("buzz_host_") + hostVoice::packLanguageCode(lang));

        if (!hostVoice::isValidToolkitDir(tk)) {
            modelCombo->clear();
            refEdit->clear();
            workDirEdit->setText(hostVoice::defaultTrainingWorkDir(lang));
            trainWorkEdit->setText(workDirEdit->text());
            statusLabel->setText(HV("Wskaż folder BuzzToolkit (np. BuzzToolkit-0.1.6-beta.3\\BuzzToolkit)."));
            loadPronFile();
            refreshQuestionPreview();
            updateUiState();
            return;
        }
        if (pythonEdit->text().trimmed().isEmpty())
            pythonEdit->setText(hostVoice::configuredPython(tk));

        auto *watcher = new QFutureWatcher<hostVoice::LanguageCatalog>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            *catalog = watcher->result();
            watcher->deleteLater();
            const QSignalBlocker block(modelCombo);
            modelCombo->clear();
            const auto targetPack = hostVoice::packLanguageCode(lang);
            int preferred = -1;
            QVector<hostVoice::VoiceEntry> ordered = catalog->voices;
            std::stable_sort(ordered.begin(), ordered.end(), [&](const auto &a, const auto &b) {
                const bool aMatch = a.lang == targetPack || (targetPack == QStringLiteral("GBR") && a.lang == QStringLiteral("INE"));
                const bool bMatch = b.lang == targetPack || (targetPack == QStringLiteral("GBR") && b.lang == QStringLiteral("INE"));
                if (aMatch != bMatch)
                    return aMatch;
                return a.trained && !b.trained;
            });
            for (const auto &v : ordered) {
                QString label = v.name;
                if (!v.lang.isEmpty())
                    label += QStringLiteral(" · ") + v.lang;
                label += v.trained ? HV(" (wytrenowany)") : HV(" (tylko próbka)");
                modelCombo->addItem(label, QVariantMap{
                    {QStringLiteral("id"), v.id},
                    {QStringLiteral("modelDir"), v.modelDir},
                    {QStringLiteral("reference"), v.reference},
                    {QStringLiteral("workDir"), v.workDir},
                });
                if (preferred < 0 && !saved.modelId.isEmpty() && v.id == saved.modelId)
                    preferred = modelCombo->count() - 1;
                if (preferred < 0 && saved.modelId.isEmpty() &&
                    (v.lang == targetPack || (targetPack == QStringLiteral("GBR") && v.lang == QStringLiteral("INE"))))
                    preferred = modelCombo->count() - 1;
            }
            if (!saved.reference.isEmpty() && (preferred < 0 || saved.modelDir.isEmpty())) {
                modelCombo->addItem(HV("Własny WAV: %1").arg(QFileInfo(saved.reference).fileName()), QVariantMap{
                    {QStringLiteral("id"), QStringLiteral("custom")},
                    {QStringLiteral("modelDir"), QString()},
                    {QStringLiteral("reference"), saved.reference},
                    {QStringLiteral("workDir"), saved.workDir},
                });
                preferred = modelCombo->count() - 1;
            }
            if (preferred >= 0)
                modelCombo->setCurrentIndex(preferred);
            const auto itemData = modelCombo->currentData().toMap();
            refEdit->setText(saved.reference.isEmpty() ? itemData.value(QStringLiteral("reference")).toString()
                                                     : (modelCombo->currentIndex() >= 0 && !itemData.value(QStringLiteral("reference")).toString().isEmpty()
                                                            ? itemData.value(QStringLiteral("reference")).toString()
                                                            : saved.reference));
            const auto effectiveWork = hostVoice::defaultTrainingWorkDir(lang, itemData.value(QStringLiteral("workDir")).toString());
            workDirEdit->setText(effectiveWork);
            trainWorkEdit->setText(effectiveWork);
            if (!catalog->error.isEmpty())
                statusLabel->setText(catalog->error);
            else if (ordered.isEmpty())
                statusLabel->setText(HV("Brak wytrenowanych modeli dla języka %1 — możesz wytrenować model w zakładce Trening głosu.").arg(targetPack));
            else
                statusLabel->setText(HV("Gotowe. Znaleziono modeli/próbek: %1.").arg(ordered.size()));
            loadPronFile();
            refreshQuestionPreview();
            updateUiState();
        });
        watcher->setFuture(QtConcurrent::run([tk, lang] { return hostVoice::listVoices(tk, lang); }));
    };

    // Sync workDir fields across Tab 0 and Tab 2.
    QObject::connect(workDirEdit, &QLineEdit::textChanged, dialog, [=](const QString &txt) {
        if (trainWorkEdit->text() != txt) {
            const QSignalBlocker block(trainWorkEdit);
            trainWorkEdit->setText(txt);
        }
        updateUiState();
    });
    QObject::connect(trainWorkEdit, &QLineEdit::textChanged, dialog, [=](const QString &txt) {
        if (workDirEdit->text() != txt) {
            const QSignalBlocker block(workDirEdit);
            workDirEdit->setText(txt);
        }
        updateUiState();
    });
    QObject::connect(discEdit, &QLineEdit::textChanged, dialog, updateUiState);
    QObject::connect(trainNameEdit, &QLineEdit::textChanged, dialog, updateUiState);
    QObject::connect(refEdit, &QLineEdit::textChanged, dialog, updateUiState);

    QObject::connect(modelCombo, &QComboBox::currentIndexChanged, dialog, [=] {
        const auto m = modelCombo->currentData().toMap();
        refEdit->setText(m.value(QStringLiteral("reference")).toString());
        const auto modelWork = m.value(QStringLiteral("workDir")).toString();
        if (!modelWork.isEmpty() && QDir(modelWork).exists())
            workDirEdit->setText(modelWork);
        updateUiState();
    });

    QObject::connect(browseToolkit, &QPushButton::clicked, dialog, [=] {
        const auto dir = QFileDialog::getExistingDirectory(dialog, HV("Wybierz folder BuzzToolkit"), toolkitEdit->text());
        if (!dir.isEmpty()) {
            toolkitEdit->setText(QDir::cleanPath(dir));
            hostVoice::setToolkitDir(dir);
            if (pythonEdit->text().trimmed().isEmpty())
                pythonEdit->setText(hostVoice::detectedVenvPython(dir));
            reloadLanguageCatalog();
        }
    });
    QObject::connect(toolkitEdit, &QLineEdit::editingFinished, dialog, [=] {
        hostVoice::setToolkitDir(toolkitEdit->text());
        if (pythonEdit->text().trimmed().isEmpty())
            pythonEdit->setText(hostVoice::detectedVenvPython(toolkitEdit->text()));
        reloadLanguageCatalog();
    });
    QObject::connect(choosePython, &QPushButton::clicked, dialog, [=] {
        const auto file = QFileDialog::getOpenFileName(dialog, HV("Wybierz interpreter Python (clone_venv / clone_venv_amd)"),
                                                       pythonEdit->text());
        if (!file.isEmpty()) {
            pythonEdit->setText(QDir::cleanPath(file));
            hostVoice::setConfiguredPython(file);
            updateUiState();
        }
    });
    QObject::connect(pythonEdit, &QLineEdit::editingFinished, dialog, [=] {
        hostVoice::setConfiguredPython(pythonEdit->text());
        updateUiState();
    });
    QObject::connect(browseRefBtn, &QPushButton::clicked, dialog, [=] {
        const auto wav = QFileDialog::getOpenFileName(dialog, HV("Wybierz nagranie referencyjne WAV"),
                                                      refEdit->text(), M("Nagranie WAV (*.wav)"));
        if (!wav.isEmpty()) {
            const QSignalBlocker block(modelCombo);
            modelCombo->addItem(HV("Własny WAV: %1").arg(QFileInfo(wav).fileName()), QVariantMap{
                {QStringLiteral("id"), QStringLiteral("custom")},
                {QStringLiteral("modelDir"), QString()},
                {QStringLiteral("reference"), wav},
                {QStringLiteral("workDir"), workDirEdit->text()},
            });
            modelCombo->setCurrentIndex(modelCombo->count() - 1);
            refEdit->setText(wav);
            updateUiState();
        }
    });
    const auto pickWorkDir = [=] {
        const auto dir = QFileDialog::getExistingDirectory(dialog, HV("Wybierz folder roboczy treningu hosta"), workDirEdit->text());
        if (!dir.isEmpty())
            workDirEdit->setText(QDir::cleanPath(dir));
    };
    QObject::connect(browseWorkBtn, &QPushButton::clicked, dialog, pickWorkDir);
    QObject::connect(browseTrainWorkBtn, &QPushButton::clicked, dialog, pickWorkDir);
    QObject::connect(browseDiscBtn, &QPushButton::clicked, dialog, [=] {
        const auto dir = QFileDialog::getExistingDirectory(dialog, HV("Wybierz folder rozpakowanej płyty gry"), discEdit->text());
        if (!dir.isEmpty())
            discEdit->setText(QDir::cleanPath(dir));
    });
    QObject::connect(addPackBtn, &QPushButton::clicked, dialog, [=] {
        const auto files = QFileDialog::getOpenFileNames(dialog, HV("Wybierz odszyfrowane paczki DLC"), {},
                                                         HV("Paczki Buzz (*.dat *.pak);;Wszystkie pliki (*.*)"));
        for (const auto &f : files)
            if (packsList->findItems(f, Qt::MatchExactly).isEmpty())
                packsList->addItem(f);
    });
    QObject::connect(removePackBtn, &QPushButton::clicked, dialog, [=] {
        delete packsList->takeItem(packsList->currentRow());
    });

    QObject::connect(trust, &QPushButton::clicked, dialog, [=] {
        const auto tk = toolkitEdit->text().trimmed();
        const auto py = pythonEdit->text().trimmed().isEmpty() ? hostVoice::anyPython(tk)
                                                               : pythonEdit->text().trimmed();
        QMessageBox confirm(QMessageBox::Warning, "BuzzToolkit",
            QStringLiteral("Allow Studio to run local code from these paths with your permissions?\n\n%1\n%2")
                .arg(tk, py), QMessageBox::Yes | QMessageBox::No, dialog);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec() != QMessageBox::Yes) return;
        if (!hostVoice::trustPair(tk, py)) {
            QMessageBox::warning(dialog, "BuzzToolkit", "Choose a valid toolkit folder and Python executable.");
            return;
        }
        pythonEdit->setText(py);
        hostVoice::setToolkitDir(tk);
        hostVoice::setConfiguredPython(py);
        reloadLanguageCatalog();
    });
    QObject::connect(refreshModelsBtn, &QPushButton::clicked, dialog, reloadLanguageCatalog);
    QObject::connect(languageCombo, &QComboBox::currentIndexChanged, dialog, reloadLanguageCatalog);
    QObject::connect(saveProfileBtn, &QPushButton::clicked, dialog, [=] {
        persistCurrentSettings();
        statusLabel->setText(HV("Zapisano ustawienia głosu hosta dla języka %1.")
                                 .arg(hostVoice::packLanguageCode(currentLang())));
    });
    QObject::connect(editQuestionPronBtn, &QPushButton::clicked, dialog, [=, &studio] {
        persistCurrentSettings();
        if (onEditQuestionPronunciation) {
            onEditQuestionPronunciation();
            refreshQuestionPreview();
            *missingCount = studio.missingNarrationCount(currentLang());
            updateUiState();
            return;
        }
        auto *pronDlg = createQuestionPronounceDialog(
            studio, dialog, [=] { tabs->setCurrentWidget(pronTab); }, currentLang());
        pronDlg->setAttribute(Qt::WA_DeleteOnClose);
        pronDlg->setWindowModality(Qt::WindowModal);
        QObject::connect(pronDlg, &QDialog::accepted, dialog, [=, &studio] {
            refreshQuestionPreview();
            *missingCount = studio.missingNarrationCount(currentLang());
            updateUiState();
        });
        pronDlg->open();
    });

    // --- Pronunciation file editor & Word Tester ---
    QObject::connect(pronReloadBtn, &QPushButton::clicked, dialog, loadPronFile);
    QObject::connect(pronExternalBtn, &QPushButton::clicked, dialog, [=] {
        if (!pronPath->isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(*pronPath));
    });
    QObject::connect(pronSaveBtn, &QPushButton::clicked, dialog, [=] {
        const auto tk = toolkitEdit->text().trimmed();
        const auto lang = currentLang();
        const auto text = pronEdit->toPlainText();
        auto *watcher = new QFutureWatcher<hostVoice::PronunciationFile>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto res = watcher->result();
            watcher->deleteLater();
            if (!res.error.isEmpty()) {
                statusLabel->setText(res.error);
                return;
            }
            *pronPath = res.path;
            pronEdit->document()->setModified(false);
            auto msg = HV("Zapisano: %1 · wpisy: %2 · liczby: %3")
                           .arg(QDir::toNativeSeparators(res.path)).arg(res.count).arg(res.numbers);
            if (!res.problems.isEmpty())
                msg += QStringLiteral("\n") + HV("Błędy składni: %1").arg(res.problems.join(QStringLiteral("; ")));
            pronPathLabel->setText(msg);
            statusLabel->setText(HV("Zapisano listę wymowy języka."));
            refreshQuestionPreview();
        });
        watcher->setFuture(QtConcurrent::run([tk, lang, text] {
            return hostVoice::savePronunciationFile(tk, lang, text);
        }));
    });

    const auto runSay = [=](bool showOnly) {
        persistCurrentSettings();
        const auto tk = toolkitEdit->text().trimmed();
        const auto py = pythonEdit->text().trimmed();
        const auto ff = configuredMediaFfmpeg();
        const auto lang = currentLang();
        const auto settings = currentSettings();
        const auto word = sayWordEdit->text().trimmed();
        const bool real = sayRealCheck->isChecked();

        *localWork = true;
        cancelToken->store(false);
        statusLabel->setText(showOnly ? HV("Sprawdzanie zapisu wymowy…") : HV("Generowanie prób wymowy słowa…"));
        progressBar->setRange(0, 0);
        progressBar->show();
        updateUiState();

        auto *watcher = new QFutureWatcher<hostVoice::SayResult>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto res = watcher->result();
            watcher->deleteLater();
            *localWork = false;
            progressBar->hide();
            if (!res.error.isEmpty()) {
                statusLabel->setText(res.error);
                updateUiState();
                return;
            }
            auto info = HV("Do modelu (%1): %2").arg(res.ttsTag, res.prepared);
            if (!res.problems.isEmpty())
                info += QStringLiteral("\n") + HV("Błędy listy: %1").arg(res.problems.join(QStringLiteral("; ")));
            sayPreparedLabel->setText(info);
            if (!showOnly) {
                sayResults->clear();
                sayLastDir->clear();
                for (int i = 0; i < res.takes.size(); ++i) {
                    const auto path = res.takes[i];
                    if (sayLastDir->isEmpty())
                        *sayLastDir = QFileInfo(path).absolutePath();
                    auto *item = new QListWidgetItem(HV("Próba %1: %2").arg(i + 1).arg(QFileInfo(path).fileName()));
                    item->setData(Qt::UserRole, path);
                    sayResults->addItem(item);
                }
                for (int i = 0; i < res.realClips.size(); ++i) {
                    const auto &rc = res.realClips[i];
                    auto *item = new QListWidgetItem(HV("Prawdziwy host %1: %2").arg(i + 1).arg(rc.second));
                    item->setData(Qt::UserRole, rc.first);
                    sayResults->addItem(item);
                }
                if (sayResults->count() > 0)
                    sayResults->setCurrentRow(0);
                statusLabel->setText(HV("Gotowe: wygenerowano %1 prób(y), prawdziwych klipów: %2.")
                                         .arg(res.takes.size()).arg(res.realClips.size()));
            } else {
                statusLabel->setText(HV("Podgląd wymowy zaktualizowany."));
            }
            updateUiState();
        });
        watcher->setFuture(QtConcurrent::run([tk, py, ff, lang, settings, word, real, showOnly, cancel = cancelToken] {
            return hostVoice::testWord(tk, py, ff, lang, settings, word, 3, real, showOnly, cancel.get());
        }));
    };
    QObject::connect(sayShowBtn, &QPushButton::clicked, dialog, [=] { runSay(true); });
    QObject::connect(sayRunBtn, &QPushButton::clicked, dialog, [=] { runSay(false); });
    QObject::connect(sayWordEdit, &QLineEdit::textChanged, dialog, updateUiState);
    QObject::connect(sayResults, &QListWidget::currentItemChanged, dialog, updateUiState);
    const auto playSelectedSay = [=] {
        auto *item = sayResults->currentItem();
        if (!item)
            return;
        const auto path = item->data(Qt::UserRole).toString();
        auto *player = new MediaPreviewDialog(path, item->text(), false, configuredMediaFfmpeg(), dialog);
        player->setAttribute(Qt::WA_DeleteOnClose);
        player->open();
    };
    QObject::connect(sayPlayBtn, &QPushButton::clicked, dialog, playSelectedSay);
    QObject::connect(sayResults, &QListWidget::itemDoubleClicked, dialog, [=] { playSelectedSay(); });
    QObject::connect(sayOpenDirBtn, &QPushButton::clicked, dialog, [=] {
        if (!sayLastDir->isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(*sayLastDir));
    });

    // --- Synthesis (Preview / Current Question / Batch) ---
    const auto startSynthesis = [=, &studio](StudioController::NarrationScope scope) {
        persistCurrentSettings();
        const auto settings = currentSettings();
        const auto tk = toolkitEdit->text().trimmed();
        const auto py = pythonEdit->text().trimmed();
        if (!studio.startHostVoice(tk, py, currentLang(), settings, scope))
            return;
        *synthWork = true;
        progressBar->setRange(0, 0);
        progressBar->show();
        statusLabel->setText(studio.status());
        updateUiState();
    };
    QObject::connect(previewBtn, &QPushButton::clicked, dialog, [=] { startSynthesis(StudioController::NarrationScope::Preview); });
    QObject::connect(generateBtn, &QPushButton::clicked, dialog, [=] { startSynthesis(StudioController::NarrationScope::Question); });
    QObject::connect(batchBtn, &QPushButton::clicked, dialog, [=] { startSynthesis(StudioController::NarrationScope::Missing); });

    QObject::connect(&studio, &StudioController::hostVoiceProgress, dialog, [=](int done, int total) {
        progressBar->setRange(0, total);
        progressBar->setValue(done);
    });
    QObject::connect(&studio, &StudioController::hostVoiceFinished, dialog,
                     [=, &studio](const QString &preview, int written, int total, bool cancelled, const QStringList &errors) {
        if (!*synthWork)
            return;
        *synthWork = false;
        progressBar->hide();
        *missingCount = studio.missingNarrationCount(currentLang());
        updateUiState();
        statusLabel->setText(cancelled ? HV("Anulowano. Zapisane nagrania: %1 z %2.").arg(written).arg(total)
                                       : HV("Zapisane nagrania: %1 z %2.").arg(written).arg(total));
        if (!errors.isEmpty()) {
            auto *failure = new QMessageBox(QMessageBox::Warning, dialog->windowTitle(), errors.first(),
                                            QMessageBox::Ok, dialog);
            failure->setTextFormat(Qt::PlainText);
            failure->setDetailedText(errors.mid(1).join('\n'));
            failure->setAttribute(Qt::WA_DeleteOnClose);
            failure->open();
        } else if (!preview.isEmpty() && !cancelled) {
            auto *player = new MediaPreviewDialog(preview, HV("Odsłuchaj próbkę"), false, configuredMediaFfmpeg(), dialog);
            player->setAttribute(Qt::WA_DeleteOnClose);
            player->open();
            QObject::connect(player, &QObject::destroyed, [preview] { QFile::remove(preview); });
        } else if (!preview.isEmpty()) {
            QFile::remove(preview);
        }
    });

    // Generate for one question keeps every take: listen to each and choose the one to use.
    QObject::connect(&studio, &StudioController::hostVoiceTakes, dialog,
                     [=, &studio](const QString &questionId, const QString &language,
                                  const QVector<hostVoice::HostVoiceTake> &takes) {
        if (!*synthWork || takes.isEmpty())
            return;
        auto *picker = new QDialog(dialog);
        picker->setAttribute(Qt::WA_DeleteOnClose);
        picker->setWindowTitle(HV("Wybierz próbę lektora"));
        auto *layout = new QVBoxLayout(picker);
        auto *info = new QLabel(HV("Wygenerowano %1 prób. Odsłuchaj każdą i wybierz tę, której chcesz użyć.")
                                    .arg(takes.size()));
        info->setWordWrap(true);
        layout->addWidget(info);
        auto *list = new QListWidget;
        list->setObjectName(QStringLiteral("hostVoiceTakes"));
        layout->addWidget(list);
        auto inUse = std::make_shared<int>(0);
        for (int i = 0; i < takes.size(); ++i) {
            if (takes[i].best)
                *inUse = i;
            auto *item = new QListWidgetItem;
            item->setData(Qt::UserRole, takes[i].path);
            list->addItem(item);
        }
        const auto label = [=] {
            for (int i = 0; i < list->count(); ++i) {
                auto text = (i == *inUse ? HV("Próba %1 (w użyciu)") : HV("Próba %1")).arg(i + 1);
                if (!takes[i].heard.isEmpty())
                    text += QStringLiteral("\n") + HV("Rozpoznano: %1").arg(takes[i].heard);
                list->item(i)->setText(text);
            }
        };
        label();
        list->setCurrentRow(*inUse);
        auto *buttons = new QHBoxLayout;
        auto *play = new QPushButton(HV("Odtwórz zaznaczone"));
        auto *use = new QPushButton(HV("Użyj tej próby"));
        auto *close = new QPushButton(HV("Zamknij"));
        buttons->addWidget(play);
        buttons->addWidget(use);
        buttons->addStretch();
        buttons->addWidget(close);
        layout->addLayout(buttons);
        const auto playTake = [=] {
            auto *item = list->currentItem();
            if (!item)
                return;
            auto *player = new MediaPreviewDialog(item->data(Qt::UserRole).toString(),
                                                  item->text().section(QLatin1Char('\n'), 0, 0), false,
                                                  configuredMediaFfmpeg(), picker);
            player->setAttribute(Qt::WA_DeleteOnClose);
            player->open();
        };
        QObject::connect(play, &QPushButton::clicked, picker, playTake);
        QObject::connect(list, &QListWidget::itemDoubleClicked, picker, [=] { playTake(); });
        const auto refresh = [=] { use->setEnabled(list->currentRow() >= 0 && list->currentRow() != *inUse); };
        QObject::connect(list, &QListWidget::currentRowChanged, picker, refresh);
        QObject::connect(use, &QPushButton::clicked, picker, [=, &studio] {
            const auto row = list->currentRow();
            if (row < 0 || !studio.useHostVoiceTake(questionId, language, takes[row].path))
                return;
            *inUse = row;
            label();
            refresh();
        });
        QObject::connect(close, &QPushButton::clicked, picker, &QDialog::accept);
        refresh();
        picker->resize(560, 360);
        picker->open();
    });

    // --- Helper for streaming line logs from background jobs (Training / GPU check / AMD setup) ---
    const QPointer<QDialog> guard(dialog);
    const auto streamLine = [guard, appendLog](const QString &line) {
        if (guard)
            QMetaObject::invokeMethod(guard.data(), [guard, appendLog, line] {
                if (guard)
                    appendLog(line);
            }, Qt::QueuedConnection);
    };

    // --- GPU Check & AMD ROCm Setup ---
    QObject::connect(testGpuBtn, &QPushButton::clicked, dialog, [=] {
        persistCurrentSettings();
        const auto tk = toolkitEdit->text().trimmed();
        const auto py = pythonEdit->text().trimmed();
        const auto dev = deviceCombo->currentData().toString();
        const bool noM = noMiopenCheck->isChecked();
        *localWork = true;
        cancelToken->store(false);
        logEdit->clear();
        tabs->setCurrentWidget(trainTab);
        statusLabel->setText(HV("Sprawdzanie GPU (voice_trainer.gpu_check)…"));
        progressBar->setRange(0, 0);
        progressBar->show();
        updateUiState();
        auto *watcher = new QFutureWatcher<SpeechResult>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto res = watcher->result();
            watcher->deleteLater();
            *localWork = false;
            progressBar->hide();
            statusLabel->setText(res.ok() ? HV("Test GPU zakończony pomyślnie.") : HV("Test GPU nie powiódł się — użyj CPU lub sprawdź sterownik."));
            if (!res.ok() && !cancelToken->load()) {
                appendLog(QStringLiteral("\n") + res.error + QStringLiteral("\n"));
            }
            updateUiState();
        });
        watcher->setFuture(QtConcurrent::run([tk, py, dev, noM, cancel = cancelToken, streamLine] {
            return hostVoice::runGpuCheck(tk, py, dev, noM, *cancel, streamLine);
        }));
    });

    QObject::connect(setupAmdBtn, &QPushButton::clicked, dialog, [=] {
        const auto confirm = QMessageBox::question(
            dialog, HV("Konfiguracja AMD ROCm"),
            HV("Uruchomić tools\\setup_amd.ps1 z BuzzToolkit, aby utworzyć środowisko clone_venv_amd z PyTorch ROCm 7.2.1?\n\n"
               "Wymagania: Python 3.12 (z launcherem py) oraz sterownik AMD Adrenalin 26.2.2+."));
        if (confirm != QMessageBox::Yes)
            return;
        const auto tk = toolkitEdit->text().trimmed();
        *localWork = true;
        cancelToken->store(false);
        logEdit->clear();
        tabs->setCurrentWidget(trainTab);
        statusLabel->setText(HV("Konfigurowanie AMD ROCm (clone_venv_amd)…"));
        progressBar->setRange(0, 0);
        progressBar->show();
        updateUiState();
        auto *watcher = new QFutureWatcher<SpeechResult>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto res = watcher->result();
            watcher->deleteLater();
            *localWork = false;
            progressBar->hide();
            if (res.ok() && !res.path.isEmpty()) {
                pythonEdit->setText(res.path);
                hostVoice::setConfiguredPython(res.path);
                statusLabel->setText(HV("Środowisko AMD ROCm jest gotowe (%1).").arg(QDir::toNativeSeparators(res.path)));
            } else {
                statusLabel->setText(cancelToken->load() ? HV("Anulowano konfigurację AMD ROCm.")
                                                         : HV("Konfiguracja AMD ROCm nie powiodła się — sprawdź log."));
                if (!res.ok() && !cancelToken->load())
                    appendLog(QStringLiteral("\n") + res.error + QStringLiteral("\n"));
            }
            updateUiState();
        });
        watcher->setFuture(QtConcurrent::run([tk, cancel = cancelToken, streamLine] {
            return hostVoice::setupAmdRuntime(tk, *cancel, streamLine);
        }));
    });

    // --- Training (voice_trainer.run) ---
    QObject::connect(trainStartBtn, &QPushButton::clicked, dialog, [=, &studio] {
        persistCurrentSettings();
        hostVoice::TrainOptions opts;
        opts.toolkitDir = toolkitEdit->text().trimmed();
        opts.python = pythonEdit->text().trimmed();
        opts.ffmpeg = configuredMediaFfmpeg();
        opts.discDir = discEdit->text().trimmed();
        opts.workDir = workDirEdit->text().trimmed();
        opts.modelName = trainNameEdit->text().trimmed();
        opts.lang = currentLang();
        const auto mode = presetCombo->currentData().toString();
        opts.preview = (mode == QStringLiteral("preview"));
        opts.preset = (mode == QStringLiteral("best")) ? QStringLiteral("best") : QStringLiteral("standard");
        opts.device = deviceCombo->currentData().toString();
        opts.noMiopen = noMiopenCheck->isChecked();
        opts.retext = retextCheck->isChecked();
        opts.retrainS3gen = retrainS3Check->isChecked();
        opts.retrainT3 = retrainT3Check->isChecked();
        opts.studioLines = studio.hostVoiceProjectLines(currentLang());
        for (int i = 0; i < packsList->count(); ++i)
            opts.packs << packsList->item(i)->text();

        *localWork = true;
        cancelToken->store(false);
        logEdit->clear();
        statusLabel->setText(opts.preview ? HV("Trwa krótki trening podglądowy…")
                                          : HV("Trwa trening głosu hosta (można przerwać i wznowić później)…"));
        progressBar->setRange(0, 0);
        progressBar->show();
        updateUiState();

        auto *watcher = new QFutureWatcher<SpeechResult>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto res = watcher->result();
            watcher->deleteLater();
            *localWork = false;
            progressBar->hide();
            if (res.ok()) {
                statusLabel->setText(opts.preview ? HV("Podgląd treningu gotowy — sprawdź log i folder preview/samples.")
                                                  : HV("Trening zakończony. Model zapisano w: %1").arg(QDir::toNativeSeparators(res.path)));
                reloadLanguageCatalog();
            } else {
                statusLabel->setText(cancelToken->load() ? HV("Trening zatrzymany (postęp zapisany na dysku).")
                                                         : HV("Trening przerwany błędem — sprawdź log."));
                if (!cancelToken->load())
                    appendLog(QStringLiteral("\n") + res.error + QStringLiteral("\n"));
                updateUiState();
            }
        });
        watcher->setFuture(QtConcurrent::run([opts, cancel = cancelToken, streamLine] {
            return hostVoice::runTraining(opts, *cancel, streamLine);
        }));
    });

    // --- Voice Report (VOICE_REPORT.txt) ---
    QObject::connect(reportBtn, &QPushButton::clicked, dialog, [=, &studio] {
        const auto s = currentSettings();
        const auto tk = toolkitEdit->text().trimmed();
        const auto lang = currentLang();
        const auto lines = studio.hostVoiceProjectLines(lang);
        *localWork = true;
        cancelToken->store(false);
        statusLabel->setText(HV("Generowanie raportu głosu…"));
        progressBar->setRange(0, 0);
        progressBar->show();
        updateUiState();

        auto *watcher = new QFutureWatcher<hostVoice::ReportResult>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto rep = watcher->result();
            watcher->deleteLater();
            *localWork = false;
            progressBar->hide();
            updateUiState();
            if (!rep.ok()) {
                statusLabel->setText(rep.error);
                return;
            }
            statusLabel->setText(HV("Raport zapisany: %1").arg(QDir::toNativeSeparators(rep.path)));

            auto *repDlg = new QDialog(dialog);
            repDlg->setObjectName(QStringLiteral("hostVoiceReportDialog"));
            repDlg->setWindowTitle(HV("Raport głosu — VOICE_REPORT.txt"));
            repDlg->setMinimumSize(720, 520);
            auto *rl = new QVBoxLayout(repDlg);
            auto *textEdit = new QPlainTextEdit(rep.text);
            textEdit->setReadOnly(true);
            textEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
            rl->addWidget(textEdit, 1);
            auto *rb = new QHBoxLayout;
            auto *useWordBtn = new QPushButton(HV("Testuj zaznaczone słowo"));
            auto *openRepBtn = new QPushButton(HV("Otwórz plik"));
            auto *closeRepBtn = new QPushButton(M("Zamknij"));
            rb->addWidget(useWordBtn);
            rb->addWidget(openRepBtn);
            rb->addStretch();
            rb->addWidget(closeRepBtn);
            rl->addLayout(rb);
            QObject::connect(useWordBtn, &QPushButton::clicked, repDlg, [=] {
                const auto sel = textEdit->textCursor().selectedText().trimmed();
                if (!sel.isEmpty()) {
                    sayWordEdit->setText(sel);
                    tabs->setCurrentWidget(pronTab);
                    repDlg->accept();
                }
            });
            QObject::connect(openRepBtn, &QPushButton::clicked, repDlg, [rep] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(rep.path));
            });
            QObject::connect(closeRepBtn, &QPushButton::clicked, repDlg, &QDialog::accept);
            repDlg->setAttribute(Qt::WA_DeleteOnClose);
            repDlg->open();
        });
        watcher->setFuture(QtConcurrent::run([tk, lang, modelDir = s.modelDir, workDir = s.workDir, lines] {
            return hostVoice::buildReport(tk, lang, modelDir, workDir, lines);
        }));
    });

    // --- Cancel / Close ---
    const auto cancelActive = [=, &studio] {
        cancelToken->store(true);
        if (*synthWork)
            studio.cancelHostVoice();
        statusLabel->setText(HV("Anulowanie bieżącego zadania…"));
    };
    QObject::connect(cancelBtn, &QPushButton::clicked, dialog, cancelActive);
    QObject::connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::reject);
    dialog->onCloseAttempt = [=] {
        if (*localWork || *synthWork) {
            cancelActive();
            return false;
        }
        persistCurrentSettings();
        return true;
    };

    reloadLanguageCatalog();
    return dialog;
}

} // namespace studio
