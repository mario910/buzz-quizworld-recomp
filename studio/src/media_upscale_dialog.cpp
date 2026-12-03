#include "media_upscale_dialog.h"

#include "controller.h"
#include "media_tools.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <memory>

namespace studio {
namespace {
using Backend = omnivoice::Backend;

class UpscaleDialog final : public QDialog {
  public:
    using QDialog::QDialog;
    std::function<void()> cancelJob;
    void reject() override {
        if (cancelJob)
            cancelJob();
        else
            QDialog::reject();
    }
};

QLabel *description(const QString &text, const char *role = "muted") {
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    label->setObjectName(role);
    return label;
}

QString dataSize(qint64 mb) {
    return QLocale().formattedDataSize(mb * 1000000, mb < 1000 ? 0 : 1, QLocale::DataSizeSIFormat);
}

QString deviceName(Backend backend) {
    if (backend == Backend::Cuda)
        return upscaleText("Karta graficzna NVIDIA");
    if (backend == Backend::Rocm)
        return upscaleText("Karta graficzna AMD");
    return upscaleText("Procesor");
}

QString runtimeStatus(const UpscaleRuntime &runtime) {
    using Origin = UpscaleRuntime::Origin;
    switch (runtime.origin) {
    case Origin::Studio: return upscaleText("Środowisko Studio gotowe. Urządzenie: %1.").arg(deviceName(runtime.backend));
    case Origin::OmniVoice: return upscaleText("Użyje środowiska OmniVoice. Urządzenie: %1.").arg(deviceName(runtime.backend));
    case Origin::System:
    case Origin::Custom: return upscaleText("Wykryto gotowe środowisko. Urządzenie: %1.").arg(deviceName(runtime.backend));
    case Origin::None: return {};
    }
    return {};
}

QString setupSummary(const UpscaleFootprint &size) {
    return upscaleText("Pobieranie: ok. %1 · Po instalacji: ok. %2").arg(dataSize(size.download), dataSize(size.installed));
}
} // namespace

void openMediaUpscaleDialog(StudioController &controller, UpscaleScope initialScope, const QString &language,
                            QWidget *parent, const std::function<bool(QWidget *)> &chooseFfmpeg) {
    if (controller.busy())
        return;
    UpscaleDialog dialog(parent);
    dialog.setObjectName("mediaUpscaleDialog");
    dialog.setWindowTitle(upscaleText("Upscaling mediów"));
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setMinimumWidth(565);
    auto *column = new QVBoxLayout(&dialog);
    column->setContentsMargins(22, 20, 22, 18);
    column->setSpacing(13);
    auto *heading = description(upscaleText("Popraw jakość mediów"), "heading");
    heading->setWordWrap(false);
    column->addWidget(heading);
    column->addWidget(description(upscaleText("Powiększ obrazki i filmy za pomocą AI na tym komputerze. Po zakończeniu Studio podmieni pliki w pytaniach. Zmianę możesz cofnąć.")));

    auto *settings = new QWidget;
    auto *fields = new QGridLayout(settings);
    fields->setContentsMargins(0, 0, 0, 0);
    fields->setVerticalSpacing(9);
    fields->setColumnStretch(1, 1);
    auto *scope = new QComboBox;
    scope->setObjectName("mediaUpscaleScope");
    const auto addScope = [&](const char *name, UpscaleScope value) {
        scope->addItem(upscaleText(name), int(value));
    };
    if (!controller.upscaleSources(UpscaleScope::Current).isEmpty())
        addScope("To pytanie", UpscaleScope::Current);
    if (!controller.upscaleSources(UpscaleScope::LastImport, language).isEmpty())
        addScope("Ostatni import", UpscaleScope::LastImport);
    addScope("Cały projekt", UpscaleScope::Project);
    scope->setCurrentIndex(std::max(0, scope->findData(int(initialScope))));
    auto *scopeLabel = new QLabel(upscaleText("Zakres"));
    scopeLabel->setBuddy(scope);
    fields->addWidget(scopeLabel, 0, 0);
    fields->addWidget(scope, 0, 1);
    auto *count = description({}, "accent");
    fields->addWidget(count, 1, 0, 1, 2);

    auto *images = new QCheckBox(upscaleText("Obrazki · Real-ESRGAN"));
    images->setChecked(true);
    fields->addWidget(images, 2, 0, 1, 2);
    auto *videos = new QCheckBox(upscaleText("Filmy"));
    videos->setChecked(true);
    fields->addWidget(videos, 3, 0);
    auto *model = new QComboBox;
    model->setObjectName("mediaUpscaleVideoModel");
    model->setAccessibleName(upscaleText("Silnik dla filmów"));
    model->addItem(upscaleText("Standardowa · Real-ESRGAN"), int(VideoUpscaler::RealEsrgan));
    model->addItem(upscaleText("Spójniejszy ruch · RealBasicVSR"), int(VideoUpscaler::RealBasicVsr));
    fields->addWidget(model, 3, 1);
    auto *modelNote = description({});
    fields->addWidget(modelNote, 4, 0, 1, 2);
    auto *environmentNote = description({});
    environmentNote->setObjectName("mediaUpscaleEnvironment");
    fields->addWidget(environmentNote, 5, 0, 1, 2);
    auto *device = new QComboBox;
    device->setObjectName("mediaUpscaleDevice");
    auto *deviceLabel = new QLabel(upscaleText("Urządzenie"));
    deviceLabel->setBuddy(device);
    fields->addWidget(deviceLabel, 6, 0);
    fields->addWidget(device, 6, 1);
    auto *browse = new QPushButton(upscaleText("Użyj własnego Pythona…"));
    browse->setObjectName("quiet");
    browse->setAutoDefault(false);
    fields->addWidget(browse, 7, 0, 1, 2, Qt::AlignLeft);

    auto *low = new QCheckBox(upscaleText("Tylko niska rozdzielczość (dłuższy bok poniżej 640 px)"));
    low->setChecked(true);
    fields->addWidget(low, 8, 0, 1, 2);
    auto *footprintNote = description({}, "accent");
    footprintNote->setObjectName("mediaUpscaleFootprint");
    fields->addWidget(footprintNote, 9, 0, 1, 2);
    auto *diskNote = description({});
    diskNote->setToolTip(QDir::toNativeSeparators(upscaleEngineDirectory().absolutePath()));
    fields->addWidget(diskNote, 10, 0, 1, 2);
    auto *ffmpegNote = description(upscaleText("Przetwarzanie filmów wymaga FFmpeg i FFprobe."));
    fields->addWidget(ffmpegNote, 11, 0, 1, 2);
    column->addWidget(settings);
    auto *message = description({});
    message->hide();
    column->addWidget(message);
    auto *details = new QPlainTextEdit;
    details->setReadOnly(true);
    details->setMaximumHeight(120);
    details->setAccessibleName(upscaleText("Szczegóły przetwarzania"));
    details->hide();
    column->addWidget(details);
    auto *progressCount = description({});
    progressCount->setObjectName("mediaUpscaleProgressCount");
    progressCount->hide();
    column->addWidget(progressCount);
    auto *progress = new QProgressBar;
    progress->setTextVisible(false);
    progress->hide();
    column->addWidget(progress);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *close = new QPushButton(upscaleText("Zamknij"));
    close->setAutoDefault(false);
    auto *start = new QPushButton(upscaleText("Przetwórz media"));
    start->setObjectName("startMediaUpscale");
    start->setProperty("primary", true);
    start->setAutoDefault(false);
    buttons->addWidget(close);
    buttons->addWidget(start);
    column->addLayout(buttons);

    int pictures = 0, movies = 0;
    UpscaleRuntime runtime;
    Backend suggested = Backend::Cpu;
    bool checked = false, checking = false;
    const auto probeCancel = std::make_shared<std::atomic_bool>(false);
    const auto selectedScope = [&] { return UpscaleScope(scope->currentData().toInt()); };
    const auto wantsBasic = [&] { return movies && videos->isChecked() &&
        model->currentData().toInt() == int(VideoUpscaler::RealBasicVsr); };
    const auto selectedOptions = [&] {
        UpscaleOptions options;
        options.images = pictures && images->isChecked();
        options.videos = movies && videos->isChecked();
        options.lowResolutionOnly = low->isChecked();
        options.videoModel = VideoUpscaler(model->currentData().toInt());
        options.installEsrgan = (options.images || (options.videos && !wantsBasic())) && realEsrganExecutable().isEmpty();
        if (wantsBasic()) {
            options.downloadBasicVsr = !realBasicVsrDownloaded();
            options.python = runtime.python;
            if (runtime.python.isEmpty() && checked && !checking && canInstallUpscaleRuntime())
                options.installBasicRuntime = Backend(device->currentData().toInt());
        }
        return options;
    };
    std::function<void(const QString &)> checkEnvironment;
    const auto refresh = [&] {
        const auto files = controller.upscaleSources(selectedScope(), language);
        movies = int(std::count_if(files.cbegin(), files.cend(), [](const auto &file) { return file.video; }));
        pictures = int(files.size()) - movies;
        count->setText(files.isEmpty() ? upscaleText("Dodaj lub odzyskaj obrazek albo film, aby poprawić jego jakość.")
                                       : upscaleText("Obrazki: %1  ·  Filmy: %2").arg(pictures).arg(movies));
        images->setVisible(pictures != 0);
        videos->setVisible(movies != 0);
        const bool videoSelected = movies && videos->isChecked();
        ffmpegNote->setVisible(videoSelected && mediaProbeExecutable(configuredMediaFfmpeg()).isEmpty());
        model->setVisible(movies != 0);
        model->setEnabled(videoSelected);
        modelNote->setVisible(videoSelected);
        modelNote->setText(wantsBasic() ? upscaleText("Analizuje sąsiednie klatki, żeby ograniczyć migotanie. Przetwarzanie zwykle trwa dłużej.")
                                       : upscaleText("Wyostrza każdą klatkę osobno. Dobry wybór na początek."));
        const bool setup = wantsBasic() && checked && !checking && runtime.python.isEmpty() && canInstallUpscaleRuntime();
        environmentNote->setVisible(wantsBasic());
        environmentNote->setText(checking ? upscaleText("Sprawdzanie gotowych środowisk i karty graficznej…")
            : !runtime.python.isEmpty() ? runtimeStatus(runtime)
            : setup ? upscaleText("Studio może zainstalować prywatne środowisko RealBasicVSR jednym kliknięciem.")
                    : upscaleText("Automatyczna instalacja jest dostępna na Windows i Linuksie x64."));
        environmentNote->setToolTip(QDir::toNativeSeparators(runtime.python));
        deviceLabel->setVisible(setup);
        device->setVisible(setup);
        browse->setVisible(wantsBasic() && !checking);
        const auto size = upscaleInstallFootprint(selectedOptions());
        const bool preparingPlan = wantsBasic() && (!checked || checking);
        footprintNote->setVisible(size.download > 0 && !preparingPlan);
        footprintNote->setText(setupSummary(size));
        diskNote->setVisible(size.download > 0 && !preparingPlan);
        const auto available = size.download > 0 ? upscaleAvailableMb() : -1;
        diskNote->setText(available < 0
            ? upscaleText("Wolne miejsce potrzebne na instalację: ok. %1.").arg(dataSize(size.required))
            : upscaleText("Wolne miejsce potrzebne na instalację: ok. %1 (dostępne: %2).")
                  .arg(dataSize(size.required), dataSize(available)));
        start->setText(size.download > 0 && !preparingPlan ? upscaleText("Pobierz i przetwórz") : upscaleText("Przetwórz media"));
        start->setEnabled(!controller.busy() && ((pictures && images->isChecked()) || videoSelected) &&
                          (!wantsBasic() || (!checking && (!runtime.python.isEmpty() || setup))));
        if (wantsBasic() && !checked && !checking)
            checkEnvironment({});
    };
    checkEnvironment = [&](const QString &custom) {
        checking = true;
        refresh();
        auto *watcher = new QFutureWatcher<QPair<UpscaleRuntime, Backend>>(&dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, &dialog, [&, watcher, custom] {
            const auto [candidate, backend] = watcher->result();
            watcher->deleteLater();
            checking = false;
            checked = true;
            if (custom.isEmpty()) {
                runtime = candidate;
                if (device->count() == 0 || backend != suggested) {
                    suggested = backend;
                    const QSignalBlocker block(device);
                    device->clear();
                    if (backend != Backend::Cpu)
                        device->addItem(deviceName(backend), int(backend));
                    device->addItem(upscaleText("Procesor · mniejsza instalacja"), int(Backend::Cpu));
                }
            } else if (candidate.python.isEmpty()) {
                message->setText(upscaleText("Wybrany Python nie uruchamia PyTorch, NumPy i Pillow."));
                message->show();
            } else {
                runtime = candidate;
                QSettings().setValue("upscale/python", runtime.python);
                message->hide();
            }
            refresh();
        });
        watcher->setFuture(QtConcurrent::run([custom, probeCancel] {
            const auto candidate = findUpscaleRuntime(*probeCancel, custom);
            const auto backend = candidate.python.isEmpty() && custom.isEmpty() && canInstallUpscaleRuntime()
                ? omnivoice::detectBackend(*probeCancel) : candidate.backend;
            return qMakePair(candidate, backend);
        }));
    };
    QObject::connect(scope, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(model, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(images, &QCheckBox::toggled, &dialog, refresh);
    QObject::connect(videos, &QCheckBox::toggled, &dialog, refresh);
    QObject::connect(device, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(browse, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getOpenFileName(&dialog, browse->text(), runtime.python);
        if (!path.isEmpty())
            checkEnvironment(path);
    });
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(start, &QPushButton::clicked, &dialog, [&] {
        if (controller.busy())
            return;
        const auto options = selectedOptions();
        const auto size = upscaleInstallFootprint(options);
        const auto title = dialog.windowTitle();
        const auto available = size.required ? upscaleAvailableMb() : -1;
        if (available >= 0 && available < size.required) {
            QMessageBox::information(&dialog, title, upscaleText("Za mało wolnego miejsca na instalację środowiska.") +
                "\n\n" + upscaleText("Wolne miejsce potrzebne na instalację: ok. %1 (dostępne: %2).")
                                .arg(dataSize(size.required), dataSize(available)));
            return;
        }
        if (options.videos && mediaProbeExecutable(configuredMediaFfmpeg()).isEmpty()) {
            if (!configuredMediaFfmpeg().isEmpty())
                QMessageBox::information(&dialog, title, upscaleText("Przetwarzanie filmów wymaga FFmpeg i FFprobe."));
            if (!chooseFfmpeg(&dialog))
                return;
            if (mediaProbeExecutable(configuredMediaFfmpeg()).isEmpty()) {
                QMessageBox::information(&dialog, title, upscaleText("Przetwarzanie filmów wymaga FFmpeg i FFprobe."));
                return;
            }
        }
        QStringList downloads;
        if (options.installBasicRuntime)
            downloads << upscaleText("Środowisko RealBasicVSR (Python, PyTorch, NumPy i Pillow) · %1")
                         .arg(deviceName(*options.installBasicRuntime));
        if (options.installEsrgan)
            downloads << upscaleText("Real-ESRGAN i model · około 46 MB");
        if (options.downloadBasicVsr)
            downloads << upscaleText("Model RealBasicVSR · około 148 MB");
        if (size.download > 0) {
            QMessageBox confirm(QMessageBox::Question, title,
                upscaleText("Studio pobierze i zapisze lokalnie następujące składniki.") + "\n\n" + downloads.join('\n') +
                    "\n\n" + setupSummary(size) + '\n' +
                    upscaleText("Wolne miejsce potrzebne na instalację: ok. %1.").arg(dataSize(size.required)),
                QMessageBox::NoButton, &dialog);
            confirm.setObjectName("mediaUpscaleInstallConfirmation");
            confirm.setTextFormat(Qt::PlainText);
            auto *download = confirm.addButton(upscaleText("Pobierz i przetwórz"), QMessageBox::AcceptRole);
            auto *abort = confirm.addButton(upscaleText("Anuluj"), QMessageBox::RejectRole);
            confirm.setDefaultButton(abort);
            confirm.exec();
            if (confirm.clickedButton() != download)
                return;
        }
        if (!controller.startMediaUpscale(selectedScope(), language, options))
            return;
        dialog.cancelJob = [&] {
            controller.cancelMediaUpscale();
            close->setEnabled(false);
            message->setText(upscaleText("Anulowanie…"));
        };
        message->setText(upscaleText("Przygotowywanie i przetwarzanie mediów…"));
        message->show();
        details->hide();
        settings->setEnabled(false);
        close->setText(upscaleText("Anuluj"));
        start->setEnabled(false);
        progress->setRange(0, 0);
        progress->show();
    });
    QObject::connect(&controller, &StudioController::mediaUpscaleProgress, &dialog, [=](int done, int total) {
        progress->setRange(0, total);
        progress->setValue(done);
        progressCount->setText(upscaleText("Plik %1 z %2").arg(done).arg(total));
        progressCount->show();
    });
    QObject::connect(&controller, &StudioController::mediaUpscaleStage, &dialog, [=](UpscaleStage stage) {
        if (!close->isEnabled())
            return;
        switch (stage) {
        case UpscaleStage::InstallingPython: message->setText(upscaleText("Przygotowywanie lokalnego Pythona…")); break;
        case UpscaleStage::InstallingPackages: message->setText(upscaleText("Instalowanie bibliotek do przetwarzania filmu…")); break;
        case UpscaleStage::DownloadingModels: message->setText(upscaleText("Przygotowywanie modeli…")); break;
        case UpscaleStage::Processing: message->setText(upscaleText("Przygotowywanie i przetwarzanie mediów…")); break;
        }
    });
    QObject::connect(&controller, &StudioController::mediaUpscaleFinished, &dialog,
                     [&](int written, int skipped, int failed, bool cancelled, const QStringList &errors) {
        dialog.cancelJob = {};
        progressCount->hide();
        progress->hide();
        close->setText(upscaleText("Zamknij"));
        close->setEnabled(true);
        settings->setEnabled(true);
        refresh();
        if (wantsBasic() && runtime.python.isEmpty() && !checking)
            checkEnvironment({});
        message->setText(cancelled ? upscaleText("Anulowano. Pytania zachowały dotychczasowe media.")
                       : upscaleText("Poprawione: %1  ·  Pominięte: %2  ·  Błędy: %3").arg(written).arg(skipped).arg(failed));
        details->setPlainText(errors.join("\n\n"));
        details->setVisible(!cancelled && !errors.isEmpty());
        close->setFocus();
    });
    refresh();
    dialog.exec();
    probeCancel->store(true);
}
} // namespace studio
