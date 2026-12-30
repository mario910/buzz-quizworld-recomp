#include <QProcess>
#include <QElapsedTimer>
#include <QProgressDialog>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QCheckBox>
#include "classic_media.h"
#include "omnivoice.h"
#include "tts.h"
#include "mods.h"
#include "studio_gallery.h"
#include "main_window.h"
#include "controller.h"
#include "import_wizard.h"
#include "host_voice_dialog.h"
#include "pronounce_dialog.h"
#include "ps3_pkg_export.h"
#include <QInputDialog>
#include <QSaveFile>
#include <QStandardPaths>
#include "pack_media.h"
#include "languages.h"
#include "localization.h"
#include "media_preview.h"
#include "media_tools.h"
#include "media_upscale_dialog.h"
#include "omnivoice.h"
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <tuple>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QStorageInfo>
#include <QProgressBar>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QJsonDocument>
#include "../../port/mod_version.h"
#include "../../port/mod_strings.h"
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTextEdit>
#include <QTextLayout>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>

namespace {
// Translation contexts "Main" and "PackDialogs" group the interface strings in studio_en.ts.
QString T(const char *text) { return QCoreApplication::translate("Main", text); }
QString P(const char *text) { return QCoreApplication::translate("PackDialogs", text); }

const buzz_mod_ui::Strings &modUi(const Localization &locale) {
    // The standalone manager can be opened from game languages that are
    // not available for the full Studio editor.
    const auto args = QCoreApplication::arguments();
    const int at = args.indexOf("--ui-language");
    const auto code = args.contains("--show-mods") && at >= 0 ? args.value(at + 1) : locale.language();
    return buzz_mod_ui::strings(code.toStdString());
}

QString roundTypeLabel(const QString &type) {
    static const QMap<QString, const char *> labels{
        {"TriggerFinger", "Szybki palec"}, {"StopTheClockChallenge", "Zatrzymaj zegar"},
        {"OverTheEdgeChallenge", "Na krawędzi"}, {"PointBuilder", "Zdobywanie punktów"},
        {"PassTheBomb", "Podaj bombę"}, {"FastestFingerFirst", "Kto pierwszy"},
        {"PieFight", "Bitwa na torty"}, {"PointStealerMix", "Kradzież punktów"},
        {"BetIt", "Obstawianie"}, {"FinalCountdown", "Odliczanie finałowe"},
        {"Eliminator", "Eliminator"}, {"OnTheSpot", "Na gorącym uczynku"},
        {"BoilingPoint", "Temperatura wrzenia"}};
    const auto label = labels.value(type);
    return label ? T(label) : type;
}

void copyFfmpegInstallCommand(QWidget *parent, const QString &command) {
    QApplication::clipboard()->setText(command);
    QMessageBox::information(parent, P("Silnik mediów (FFmpeg)"),
                             T("Uruchom skopiowane polecenie w terminalu, a potem wróć do Studio.\n\n%1")
                                 .arg(command));
}

const QColor answerColors[4] = {QColor("#689EFF"), QColor("#F4AD63"), QColor("#96D471"), QColor("#E9D878")};

struct Subject {
    const char *name;
    int id, sub;
};
// Quiz World subjects and their default subcategory.
const Subject subjects[] = {{"Nauka i przyroda", 235, 237}, {"Sztuka i literatura", 177, 179},
                            {"Historia i wydarzenia", 182, 184}, {"Czas wolny", 188, 191},
                            {"Film", 199, 208}, {"Muzyka", 175, 224},
                            {"Ludzie", 230, 232}, {"Sport", 174, 247},
                            {"Świat", 250, 253}, {"Telewizja", 257, 271}};
QVector<QPair<int, const char *>> subcategories(int subject) {
    switch (subject) {
    case 235: return {{237, "Nauka"}, {236, "Internet i technologia"}, {238, "Człowiek"},
                      {239, "Fizyka i chemia"}, {240, "Przyroda"}};
    case 177: return {{179, "Książki i pisarze"}, {178, "Sztuka i artyści"}, {181, "Teatr"}};
    case 182: return {{184, "Historia"}, {183, "Aktualności"}, {187, "Trendy"}};
    case 188: return {{191, "Zainteresowania"}, {189, "Dom"}, {196, "Gry i zabawy"}};
    case 199: return {{208, "Kino"}};
    case 175: return {{224, "Muzyka popularna"}};
    case 230: return {{232, "Społeczeństwo"}};
    case 174: return {{247, "Dyscypliny sportowe"}};
    case 250: return {{253, "Geografia"}, {251, "Wierzenia"}};
    case 257: return {{271, "Programy TV"}};
    default: return {};
    }
}

void fillCategorySubjects(QComboBox *combo, const QVariantList &ownCategories) {
    combo->clear();
    for (const auto &subject : subjects)
        combo->addItem(T(subject.name), subject.id);
    bool separated = false;
    for (const auto &value : ownCategories) {
        const auto category = value.toMap();
        if (category["parent"].toInt())
            continue;
        if (!separated)
            combo->insertSeparator(combo->count());
        separated = true;
        combo->addItem(category["name"].toString(), category["id"]);
    }
}

void fillCategoryChildren(QComboBox *combo, int subject, const QVariantList &ownCategories) {
    combo->clear();
    if (!subject)
        return;
    for (const auto &[id, name] : subcategories(subject))
        combo->addItem(T(name), id);
    for (const auto &value : ownCategories) {
        const auto category = value.toMap();
        if (category["parent"].toInt() == subject)
            combo->addItem(category["name"].toString(), category["id"]);
    }
}

QLabel *label(const QString &text, const char *role = nullptr, QWidget *parent = nullptr) {
    auto *l = new QLabel(text, parent);
    if (role)
        l->setObjectName(role);
    l->setTextFormat(Qt::PlainText);
    return l;
}
QPushButton *button(const QString &text, const char *role = nullptr) {
    auto *b = new QPushButton(text);
    if (role)
        b->setObjectName(role);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}
QFrame *divider(bool vertical = false) {
    auto *f = new QFrame;
    f->setObjectName("divider");
    if (vertical)
        f->setFixedWidth(1);
    else
        f->setFixedHeight(1);
    return f;
}
void restyle(QWidget *w) {
    w->style()->unpolish(w);
    w->style()->polish(w);
}
QString fileName(const QString &path) {
    const auto name = QFileInfo(path).fileName();
    return name.size() > 26 ? name.left(15) + QChar(0x2026) + name.right(10) : name;
}

// Category names fit the game's chooser: at most 40 characters.
class LimitedTextDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override {
        auto *editor = QStyledItemDelegate::createEditor(parent, option, index);
        if (auto *line = qobject_cast<QLineEdit *>(editor))
            line->setMaxLength(40);
        return editor;
    }
};

// Question cards in the library list.
class QuestionDelegate final : public QStyledItemDelegate {
  public:
    const QString *currentId = nullptr;
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {300, 124}; }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRect r = option.rect.adjusted(14, 4, -14, -4);
        const bool chosen = currentId && index.data(QuestionModel::Uid).toString() == *currentId;
        const bool hovered = option.state & QStyle::State_MouseOver;
        QPainterPath card;
        card.addRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
        p->fillPath(card, chosen ? QColor("#302451") : hovered ? QColor("#29284A") : QColor("#1F1F36"));
        p->setPen(chosen ? QColor("#7A62B0") : QColor("#36365A"));
        p->drawPath(card);
        if (chosen) {
            p->setPen(Qt::NoPen);
            p->setBrush(QColor("#C4A5FF"));
            p->drawRoundedRect(QRectF(r.left() + 1, r.center().y() - 19, 3, 38), 1.5, 1.5);
        }
        const auto category = index.data(QuestionModel::Category).toString();
        const bool valid = index.data(QuestionModel::Valid).toBool();
        const auto content = studio::QuestionContentType(index.data(QuestionModel::ContentType).toInt());
        auto kind = content == studio::QuestionContentType::Video ? T("WIDEO")
                    : content == studio::QuestionContentType::Picture ? T("OBRAZ") : T("TEKST");
        if (index.data(QuestionModel::Music).toBool())
            kind += " · " + T("Muzyka").toUpper();
        if (!valid)
            kind += " · " + T("SZKIC");
        QFont small = option.font;
        small.setPixelSize(10);
        p->setFont(small);
        p->setPen(chosen ? QColor("#C4A5FF") : QColor("#C4BFD9"));
        const QRect top(r.left() + 16, r.top() + 10, r.width() - 32, 16);
        QFont tiny = small;
        tiny.setPixelSize(8);
        tiny.setLetterSpacing(QFont::AbsoluteSpacing, 0.7);
        const int categoryWidth = std::max(0, top.width() - QFontMetrics(tiny).horizontalAdvance(kind) - 10);
        p->drawText(QRect(top.left(), top.top(), categoryWidth, top.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(category, Qt::ElideRight, categoryWidth));
        p->setFont(tiny);
        p->setPen(valid ? QColor("#C4BFD9") : QColor("#FFCF63"));
        p->drawText(top, Qt::AlignRight | Qt::AlignVCenter, kind);
        QFont title = option.font;
        title.setPixelSize(13);
        title.setWeight(QFont::Medium);
        p->setFont(title);
        p->setPen(QColor("#F5F3FF"));
        auto text = index.data(QuestionModel::Title).toString();
        if (text.isEmpty())
            text = T("Nowe pytanie");
        const QRect body(r.left() + 16, r.top() + 32, r.width() - 32, 42);
        QString shown;
        {
            // Two lines at most, elided.
            QTextLayout layout(text, title);
            layout.beginLayout();
            int lines = 0;
            while (lines < 2) {
                auto line = layout.createLine();
                if (!line.isValid())
                    break;
                line.setLineWidth(body.width());
                const auto part = text.mid(line.textStart(), line.textLength());
                shown += lines == 1 && line.textStart() + line.textLength() < text.size()
                             ? p->fontMetrics().elidedText(text.mid(line.textStart()), Qt::ElideRight, body.width())
                             : part;
                ++lines;
            }
            layout.endLayout();
        }
        p->drawText(body, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, shown);
        const int level = index.data(QuestionModel::Difficulty).toInt();
        p->setPen(Qt::NoPen);
        for (int i = 0; i < 3; ++i) {
            p->setBrush(i < level ? (chosen ? QColor("#C4A5FF") : QColor("#8F89A8")) : QColor("#3A3958"));
            p->drawRoundedRect(QRectF(r.left() + 16 + i * 15, r.bottom() - 18, 12, 3), 1.5, 1.5);
        }
        QFont foot = option.font;
        foot.setPixelSize(9);
        p->setFont(foot);
        p->setPen(QColor("#C4BFD9"));
        const char *levels[] = {"", "Łatwe", "Średnie", "Trudne"};
        const auto difficulty = level >= 1 && level <= 3 ? T(levels[level]) : QString();
        const int difficultyWidth = p->fontMetrics().horizontalAdvance(difficulty);
        p->drawText(QRect(r.left() + 64, r.bottom() - 24, difficultyWidth, 14), Qt::AlignLeft | Qt::AlignVCenter,
                    difficulty);
        const int left = r.left() + 64 + difficultyWidth + 10;
        const int right = r.right() - 16;
        const auto tagsText = index.data(QuestionModel::Audio).toBool()
            ? p->fontMetrics().elidedText(T("Lektor"), Qt::ElideRight, std::max(0, right - left)) : QString();
        const int tagsWidth = p->fontMetrics().horizontalAdvance(tagsText);
        const int sourceWidth = std::max(0, right - left - (tagsWidth ? tagsWidth + 8 : 0));
        p->setPen(QColor("#8F89A8"));
        p->drawText(QRect(left, r.bottom() - 24, sourceWidth, 14), Qt::AlignRight | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data(QuestionModel::Source).toString(), Qt::ElideRight, sourceWidth));
        if (tagsWidth) {
            p->setPen(QColor("#C4A5FF"));
            p->drawText(QRect(right - tagsWidth, r.bottom() - 24, tagsWidth, 14),
                        Qt::AlignRight | Qt::AlignVCenter, tagsText);
        }
        p->restore();
    }
};

// "How the players see it": question, picture and the four coloured answers.
class PreviewWidget final : public QWidget {
  public:
    std::function<QVariantMap()> question;
    using QWidget::QWidget;

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto q = question ? question() : QVariantMap();
        const QRectF frame = QRectF(rect()).adjusted(28, 50, -28, -50);
        p.setFont(font());
        QFont caption = font();
        caption.setPixelSize(10);
        caption.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        p.setFont(caption);
        p.setPen(QColor("#C4BFD9"));
        p.drawText(QRectF(28, 18, width() - 56, 24), Qt::AlignLeft | Qt::AlignVCenter, T("TAK ZOBACZĄ JE GRACZE"));
        QPainterPath card;
        card.addRoundedRect(frame, 16, 16);
        p.fillPath(card, QColor("#151527"));
        p.setPen(QColor("#59467B"));
        p.drawPath(card);
        QRectF area = frame.adjusted(24, 24, -24, -24);
        QFont small = font();
        small.setPixelSize(11);
        p.setFont(small);
        p.setPen(QColor("#C4A5FF"));
        p.drawText(QRectF(area.left(), area.top(), area.width(), 18), Qt::AlignLeft, q["category_name"].toString());
        QFont title = font();
        title.setPixelSize(25);
        title.setWeight(QFont::DemiBold);
        p.setFont(title);
        p.setPen(QColor("#F5F3FF"));
        const auto text = q["question"].toString().isEmpty() ? T("Treść pytania") : q["question"].toString();
        const QRectF textRect(area.left(), area.top() + 28, area.width(), 1000);
        const QRectF used = p.boundingRect(textRect, Qt::TextWordWrap, text);
        p.drawText(textRect, Qt::TextWordWrap, text);
        qreal y = used.bottom() + 18;
        const auto answers = q["answers"].toList();
        const auto pictures = q["answer_images"].toList();
        const qreal answerHeight = 50, gap = 10;
        const qreal answersTop = area.bottom() - 4 * answerHeight - 3 * gap;
        const auto image = q["image"].toString();
        if (!image.isEmpty()) {
            QImageReader reader(image);
            reader.setAutoTransform(true);
            const QImage picture = reader.read();
            if (!picture.isNull() && answersTop - y > 40) {
                const QSizeF box(area.width(), std::min<qreal>(210, answersTop - y - 18));
                const QSizeF scaled = QSizeF(picture.size()).scaled(box, Qt::KeepAspectRatio);
                p.drawImage(QRectF(area.left() + (area.width() - scaled.width()) / 2, y, scaled.width(),
                                   scaled.height()),
                            picture);
            }
        }
        QFont answerFont = font();
        answerFont.setPixelSize(16);
        p.setFont(answerFont);
        for (int i = 0; i < 4; ++i) {
            const QRectF box(area.left(), answersTop + i * (answerHeight + gap), area.width(), answerHeight);
            QPainterPath path;
            path.addRoundedRect(box, 8, 8);
            p.fillPath(path, answerColors[i].darker(360));
            p.setPen(answerColors[i]);
            p.drawPath(path);
            if (!pictures.value(i).toString().isEmpty()) {
                const auto icon = QIcon(pictures.value(i).toString());
                icon.paint(&p, box.adjusted(8, 3, -8, -3).toRect(), Qt::AlignCenter);
                continue;
            }
            p.setPen(QColor("#F5F3FF"));
            p.drawText(box.adjusted(16, 0, -16, 0), Qt::AlignVCenter | Qt::TextWordWrap,
                       answers.value(i).toString());
        }
        QFont note = font();
        note.setPixelSize(11);
        p.setFont(note);
        p.setPen(QColor("#C4BFD9"));
        p.drawText(QRectF(28, height() - 40, width() - 56, 30), Qt::AlignLeft | Qt::AlignVCenter,
                   T("Podgląd układu pytania. Poprawna odpowiedź jest ukryta."));
    }
};

// Path field with a browse button (the build and install dialogs).
QLineEdit *pathRow(QVBoxLayout *layout, const QString &caption, const char *name,
                   const std::function<void(QLineEdit *)> &browse, QCheckBox *enabledWhenChecked = nullptr, const QString &browseLabel = {}) {
    layout->addWidget(label(caption, "small"));
    auto *row = new QHBoxLayout;
    auto *edit = new QLineEdit;
    if (name)
        edit->setObjectName(name);
    row->addWidget(edit, 1);
    auto *choose = button(browseLabel.isEmpty() ? P("Wybierz…") : browseLabel);
    QObject::connect(choose, &QPushButton::clicked, edit, [edit, browse] { browse(edit); });
    if (enabledWhenChecked) {
        const auto update = [edit, choose](bool enabled) {
            edit->setEnabled(enabled);
            choose->setEnabled(enabled);
        };
        QObject::connect(enabledWhenChecked, &QCheckBox::toggled, edit, update);
        update(enabledWhenChecked->isChecked());
    }
    row->addWidget(choose);
    layout->addLayout(row);
    return edit;
}
const QStringList titleIds{"BCES00647", "BCES00644", "BCES00645", "BCES00440", "BCUS98209"};
QString replacementWarning(const QString &fileName) {
    return P("Paczka %1 jest już zainstalowana. Instalacja zastąpi ją i utworzy kopię zapasową.").arg(fileName);
}
void updateInstallWarning(QLabel *warning, const QString &runtime, const QString &titleId, const QString &fileName) {
    const bool replacing = studio::hasInstalledPack(studio::localPath(runtime), titleId, fileName);
    if (replacing)
        warning->setText(replacementWarning(fileName));
    warning->setVisible(replacing);
}
std::optional<bool> confirmPackReplacement(QWidget *parent, const QString &runtime, const QString &titleId,
                                           const QString &fileName) {
    if (!studio::hasInstalledPack(studio::localPath(runtime), titleId, fileName))
        return false;
    QMessageBox confirmation(QMessageBox::Warning, P("Zastąpić zainstalowaną paczkę?"), replacementWarning(fileName),
                             QMessageBox::NoButton, parent);
    confirmation.setObjectName("confirmPackReplacement");
    auto *cancel = confirmation.addButton(P("Anuluj"), QMessageBox::RejectRole);
    auto *replace = confirmation.addButton(P("Zastąp paczkę"), QMessageBox::AcceptRole);
    confirmation.setDefaultButton(cancel);
    confirmation.exec();
    return confirmation.clickedButton() == replace ? std::optional<bool>(true) : std::nullopt;
}
} // namespace

MainWindow::MainWindow(StudioController &studioController, Localization &localization, QWidget *parent)
    : QMainWindow(parent), studio(studioController), i18n(localization) {
    studio.setNewProjectLanguage(i18n.language());
    setMinimumSize(1120, 760);
    resize(1440, 940);
    buildUi();
    connect(&studio, &StudioController::contentChanged, this, &MainWindow::refreshContent);
    connect(&studio, &StudioController::projectReplaced, this, &MainWindow::clearBuildReview);
    connect(&studio, &StudioController::selectionChanged, this, &MainWindow::refreshSelection);
    connect(&studio, &StudioController::currentMusicRecovered, this, [this](const QString &path) {
        playMedia(path, T("Muzyka"));
    });
    connect(&studio, &StudioController::currentNarrationRecovered, this, [this](const QString &path) {
        playMedia(path, T("Lektor pytania"));
    });
    connect(&studio, &StudioController::currentVideoRecovered, this, [this](const QString &path) {
        playMedia(path, T("WIDEO"), true);
    });
    connect(&studio, &StudioController::filterChanged, this, [this] {
        if (countText)
            countText->setText(QString::number(studio.visibleCount()) + T(" pytań") +
                               (categoryFilter.isEmpty() ? QString() : " · " + categoryFilter));
        refreshContent();
    });
    connect(&studio, &StudioController::statusChanged, this, [this] {
        if (statusText)
            statusText->setText(studio.status());
        if (overlayText)
            overlayText->setText(studio.status());
    });
    connect(&studio, &StudioController::historyChanged, this, &MainWindow::refreshHistory);
    connect(&studio, &StudioController::busyChanged, this, &MainWindow::refreshBusy);
    connect(&studio, &StudioController::buildProgressChanged, this, &MainWindow::refreshBusy);
    connect(&studio, &StudioController::sourceMediaProgress, this, &MainWindow::refreshBusy);
    connect(&studio, &StudioController::mediaFfmpegRequired, this, [this] {
        if (chooseMediaFfmpeg())
            studio.recoverSourceMedia();
        else
            buildAfterMediaRecovery = false;
    });
    connect(&studio, &StudioController::sourceMediaRecoveryFinished, this, [this](const QStringList &errors) {
        mediaRecoveryErrors = errors;
        const bool openBuilder = buildAfterMediaRecovery;
        buildAfterMediaRecovery = false;
        if (openBuilder)
            openExportDialog();
    });
    connect(&studio, &StudioController::projectReplaced, this, [this] { mediaRecoveryErrors.clear(); });
    connect(&studio, &StudioController::errorOccurred, this, [this](const QString &message) {
        if (!importWizard || !importWizard->showImportError(message))
            showError(message);
    });
    connect(&studio, &StudioController::chooseImportRounds, this, [this](int count, bool existing) {
        using Choice = StudioController::ImportRounds;
        auto *parent = importWizard && importWizard->isVisible() ? static_cast<QWidget *>(importWizard.data()) : this;
        QMessageBox box(QMessageBox::Question, T("Importuj"), T("Pytania z rund Classic Rounds: %1").arg(count),
                        QMessageBox::NoButton, parent);
        box.setObjectName("importRoundsDialog");
        auto note = T("Zachowaj specjalne rundy w Recompie z modem Classic Rounds albo zamień je na pytania jednokrotnego wyboru dla Quiz World, PS3 i RPCS3. Pytania, których nie da się przekształcić, zostaną pominięte i uwzględnione w raporcie.");
        if (existing)
            note += "\n\n" + T("Projekt zawiera już rundy wymagające moda. Wybór dotyczy tylko importowanych pytań.");
        box.setInformativeText(note);
        auto *keep = box.addButton(T("Zachowaj rundy z modem"), QMessageBox::AcceptRole);
        auto *convert = box.addButton(T("Konwertuj bez modów"), QMessageBox::ActionRole);
        auto *cancel = box.addButton(P("Anuluj"), QMessageBox::RejectRole);
        keep->setObjectName("keepModRounds");
        convert->setObjectName("convertModRounds");
        box.setDefaultButton(keep);
        box.setEscapeButton(cancel);
        box.exec();
        return box.clickedButton() == keep ? Choice::Keep :
               box.clickedButton() == convert ? Choice::Convert : Choice::Cancel;
    });
    connect(&studio, &StudioController::importLanguageRequested, this, &MainWindow::showImportLanguages);
    connect(&studio, &StudioController::licenseRequested, this,
            [this](const QUrl &source, bool append, const QString &contentId, const QString &message) {
        if (!importWizard || !importWizard->requestLicense(contentId, message))
            askLicense(source, append, contentId, message);
    });
    connect(&studio, &StudioController::packFinished, this, &MainWindow::showPackResult);
    connect(&studio, &StudioController::packReviewRequired, this, &MainWindow::showPackResult);
    connect(&i18n, &Localization::languageChanged, this, [this] {
        studio.setNewProjectLanguage(i18n.language());
        commitEdits();
        // Rebuild after the current event: the language menu item is still in use.
        QTimer::singleShot(0, this, [this] { buildUi(); });
    });
    auto shortcut = [this](QKeySequence key, std::function<void()> action) {
        connect(new QShortcut(key, this), &QShortcut::activated, this, action);
    };
    shortcut(QKeySequence::Save, [this] { save(); });
    shortcut(QKeySequence::SaveAs, [this] { saveAs(); });
    shortcut(QKeySequence::Open, [this] { chooseProject(); });
    shortcut(QKeySequence::New, [this] { newPack(); });
    shortcut(QKeySequence::Undo, [this] {
        commitEdits();
        studio.undo();
    });
    shortcut(QKeySequence::Redo, [this] {
        commitEdits();
        studio.redo();
    });
}

QVariantMap MainWindow::current() const { return studio.current(); }

void MainWindow::buildUi() {
    const auto searchText = search ? search->text() : QString();
    filterButtons.clear();
    tabButtons.clear();
    busyDisabled.clear();
    answerEdits.clear();
    correctButtons.clear();
    answerPictures.clear();
    removeAnswerPictures.clear();
    answerRows.clear();
    auto *root = new QWidget;
    root->setObjectName("root");
    auto *outer = new QVBoxLayout(root);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    advancedStudio = QSettings().value("advancedStudio", false).toBool();
    auto *header = buildHeader();
    outer->addWidget(header);
    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(16, 8, 16, 8);
    bar->setSpacing(8);
    auto *mode = new QTabBar;
    mode->setObjectName("studioMode");
    mode->setDrawBase(false);
    mode->setExpanding(false);
    const bool pl = i18n.language() == "pl";
    mode->addTab(pl ? "Uproszczony" : "Simple");
    mode->addTab(pl ? "Zaawansowany" : "Advanced");
    mode->setAccessibleName(pl ? "Tryb Studio" : "Studio mode");
    mode->setCurrentIndex(advancedStudio ? 1 : 0);
    bar->addWidget(mode);
    bar->addStretch();
    auto *categoryShortcut = button(T("Kategorie paczki…"), "quiet");
    categoryShortcut->setObjectName("studioCategories");
    connect(categoryShortcut, &QPushButton::clicked, this, &MainWindow::openPackCategories);
    auto *rounds = button(T("Plan rund…"), "quiet");
    rounds->setObjectName("studioRounds");
    connect(rounds, &QPushButton::clicked, this, &MainWindow::openRoundPlans);
    for (auto *b : {categoryShortcut, rounds}) {
        bar->addWidget(b);
        busyDisabled << b;
    }
    const auto setMode = [this, header](int index) {
        advancedStudio = index == 1;
        for (auto *action : header->findChildren<QAction *>())
            if (action->property("advancedTool").toBool())
                action->setVisible(advancedStudio);
    };
    setMode(mode->currentIndex());
    connect(mode, &QTabBar::currentChanged, header, [this, setMode](int index) {
        setMode(index);
        voiceTools->setVisible(advancedStudio);
        QSettings().setValue("advancedStudio", advancedStudio);
    });
    outer->addLayout(bar);
    auto *columns = new QHBoxLayout;
    columns->setSpacing(0);
    columns->addWidget(buildSidebar());
    columns->addWidget(buildList(), 4);
    columns->addWidget(divider(true));
    columns->addWidget(buildEditor(), 6);
    outer->addLayout(columns, 1);
    outer->addWidget(buildFooter());
    buildOverlay(root);
    setCentralWidget(root); // Deletes the previous build.
    search->setText(searchText);
    refreshContent();
    refreshSelection();
    refreshHistory();
    refreshBusy();
    setEditorTab(editorTab);
}

QWidget *MainWindow::buildHeader() {
    auto *hero = new QFrame;
    hero->setObjectName("hero");
    hero->setFixedHeight(78);
    auto *row = new QHBoxLayout(hero);
    row->setContentsMargins(24, 0, 24, 0);
    row->setSpacing(14);
    auto *icon = new QLabel;
    icon->setPixmap(QIcon(":/studio.png").pixmap(38, 38));
    row->addWidget(icon);
    auto *brand = new QVBoxLayout;
    brand->setSpacing(1);
    brand->addStretch();
    brand->addWidget(label("QUESTION STUDIO  /  PC EDITION", "brand"));
    brand->addWidget(label("Buzz! Quiz World", "title"));
    brand->addStretch();
    row->addLayout(brand);
    row->addSpacing(20);
    auto *line = divider(true);
    line->setFixedHeight(34);
    row->addWidget(line);
    row->addSpacing(8);
    auto *pack = new QVBoxLayout;
    pack->setSpacing(3);
    pack->addStretch();
    packTitle = label({}, "packTitle");
    packTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    packTitle->setTextFormat(Qt::PlainText);
    saveState = label({}, "small");
    pack->addWidget(packTitle);
    pack->addWidget(saveState);
    pack->addStretch();
    row->addLayout(pack, 1);
    languageButton = button({});
    languageButton->setToolTip(T("Język pytań"));
    connect(languageButton, &QPushButton::clicked, this, &MainWindow::openProjectLanguages);
    auto *newButton = button(T("Nowa paczka"));
    newButton->setObjectName("newPackButton");
    connect(newButton, &QPushButton::clicked, this, &MainWindow::newPack);
    auto *open = button(T("Otwórz"));
    open->setObjectName("openLibraryButton");
    open->setToolTip(T("Otwórz bibliotekę"));
    connect(open, &QPushButton::clicked, this, &MainWindow::chooseProject);
    auto *import = button(T("↓  Importuj"));
    import->setObjectName("openImportWizardButton");
    connect(import, &QPushButton::clicked, this, [this] { openImportWizard(); });
    auto *saveButton = button(T("Zapisz projekt"));
    connect(saveButton, &QPushButton::clicked, this, [this] { save(); });
    buildButton = button(T("Zbuduj paczkę"), "primary");
    buildButton->setObjectName("buildPackButton");
    buildButton->setProperty("primary", true);
    buildButton->setStyleSheet(
        "QPushButton{background:#ffcf63;color:#271b23;border:2px solid #ffcf63;font-weight:bold;padding:4px 20px;}"
        "QPushButton:hover{background:#ffe298;}QPushButton:disabled{background:#2c2b42;color:#a09ab3;"
        "border-color:#46445e;}");
    connect(buildButton, &QPushButton::clicked, this, &MainWindow::openBuild);
    auto *more = button(QStringLiteral("···"));
    auto *menu = new QMenu(more);
    menu->addAction(QString::fromUtf8(modUi(i18n).mods) + "…", this, &MainWindow::openMods);
    auto *buildItem = menu->addAction(T("Zbuduj paczkę .edat…"), this, &MainWindow::openBuild);
    menu->addAction(P("Zarządzaj zainstalowanymi paczkami…"), this, &MainWindow::openInstalledPacks)
        ->setObjectName("manageInstalledPacks");
    menu->addAction(T("Zainstaluj paczkę .edat…"), this, [this] {
        commitEdits();
        const auto file = QFileDialog::getOpenFileName(this, P("Wybierz paczkę do instalacji"), {}, "EDAT (*.edat)");
        if (!file.isEmpty())
            openInstall(file);
    });
    menu->addSeparator();
    auto *languages = menu->addMenu(T("Język interfejsu"));
    auto *languageGroup = new QActionGroup(languages);
    for (const auto &[code, name] : Localization::languages()) {
        auto *item = languages->addAction(name);
        item->setCheckable(true);
        item->setChecked(i18n.language() == code);
        languageGroup->addAction(item);
        connect(item, &QAction::triggered, this, [this, code = code] { i18n.setLanguage(code); });
    }
    menu->addAction(T("Języki paczki…"), this, &MainWindow::openProjectLanguages);
    menu->addAction(T("Kategorie paczki…"), this, &MainWindow::openPackCategories);
    menu->addAction(T("Plan rund…"), this, &MainWindow::openRoundPlans)->setObjectName("editRoundPlans");
    const int firstTool = menu->actions().size();
    // Mod host-voice.
    auto *hostVoice = menu->addAction(QCoreApplication::translate("HostVoice", "Głos hosta (BuzzToolkit)…"), this,
                                      [this] { openHostVoice(); });
    hostVoice->setObjectName("openHostVoice");
    menu->addAction(QStringLiteral("OmniVoice…"), this, &MainWindow::openOmniVoice)->setObjectName("openOmniVoice");
    auto *assignCategories = menu->addAction(T("Przypisz kategorie po imporcie…"), this,
                                             [this] { openImportedCategories(false, this); });
    connect(menu, &QMenu::aboutToShow, assignCategories, [this, assignCategories] {
        assignCategories->setEnabled(!studio.busy() && studio.hasImportedSections());
    });
    auto *recoverMedia = menu->addAction(T("Odzyskaj media z gry"), this, &MainWindow::recoverSourceMedia);
    auto *upscale = menu->addAction(studio::upscaleText("Popraw jakość mediów…"), this, [this] {
        openMediaUpscale(studio::UpscaleScope::Project, {}, this);
    });
    upscale->setObjectName("upscaleProjectMedia");
    connect(menu, &QMenu::aboutToShow, upscale, [this, upscale] { upscale->setEnabled(!studio.busy()); });
    menu->addAction(tr("Build a mod data PKG…"), this, [this] {
        const auto title = QInputDialog::getItem(this, "PKG", tr("Game title ID"),
            {"BCES00647", "BCES00644", "BCES00645", "BCES00440", "BCUS98209"}, 0, false);
        if (title.isEmpty()) return;
        QStringList folders;
        for (;;) {
            auto dir = QFileDialog::getExistingDirectory(this, tr("Choose a mod folder containing USRDIR"));
            if (dir.isEmpty()) return;
            folders << dir;
            if (QMessageBox::question(this, "PKG", tr("Include another mod folder?")) != QMessageBox::Yes) break;
        }
        auto out = QFileDialog::getSaveFileName(this, tr("Save mod data package"), "BuzzMods.pkg", "PKG (*.pkg)");
        if (out.isEmpty()) return;
        try {
            studio::ps3::writeModPackage(out, title, folders);
            QMessageBox::information(this, "PKG", QDir::toNativeSeparators(out));
        } catch (const std::exception &e) {
            QMessageBox::warning(this, "PKG", QString::fromUtf8(e.what()));
        }
    });
    auto *packageKey = menu->addAction(T("Plik klucza paczki (RPCS3/PS3)…"), this, [this] {
        auto path = QFileDialog::getOpenFileName(this, T("Wybierz 16-bajtowy plik klucza"));
        if (path.isEmpty()) return;
        if (QFileInfo(path).size() != 16) {
            QMessageBox::warning(this, "PKG", T("Plik klucza musi mieć dokładnie 16 bajtów."));
            return;
        }
        QSettings().setValue("build/packageKeyFile", path);
    });
    auto *clips = menu->addMenu(T("Klipy lektora i muzyki"));
    clips->setObjectName("audioClipsMenu");
    clips->addAction(T("Eksportuj nagrania lektora…"), this, [this] { exportClips(false); })
        ->setObjectName("exportNarrationClips");
    clips->addAction(T("Importuj nagrania lektora…"), this, [this] { importClips(false); })
        ->setObjectName("importNarrationClips");
    clips->addSeparator();
    clips->addAction(T("Eksportuj fragmenty muzyczne…"), this, [this] { exportClips(true); })
        ->setObjectName("exportMusicClips");
    clips->addAction(T("Importuj fragmenty muzyczne…"), this, [this] { importClips(true); })
        ->setObjectName("importMusicClips");
    connect(menu, &QMenu::aboutToShow, clips, [this, clips] {
        clips->setEnabled(!studio.busy() && studio.totalCount() > 0);
    });
    for (auto *action : menu->actions().mid(firstTool))
        if (action != recoverMedia && action != assignCategories && action != packageKey)
            action->setProperty("advancedTool", true);
    menu->addAction(T("Pytania wymagające mediów"), this, [this] { showUnresolvedMedia(mediaRecoveryErrors); });
    menu->addAction(P("Silnik mediów (FFmpeg)"), this, [this] { chooseMediaFfmpeg(); });
    menu->addSeparator();
    menu->addAction(T("Zapisz jako…"), this, [this] { saveAs(); });
    menu->addAction(T("Eksportuj projekt z mediami (.buzzproject)…"), this, [this] {
        commitEdits();
        auto file = QFileDialog::getSaveFileName(this, T("Eksportuj projekt z mediami"), {},
                                                 T("Archiwum projektu (*.buzzproject)"));
        if (!file.isEmpty()) {
            if (!file.endsWith(".buzzproject", Qt::CaseInsensitive))
                file += ".buzzproject";
            studio.exportProject(QUrl::fromLocalFile(file));
        }
    });
    menu->addAction(T("Eksport JSON dla buzzpack…"), this, [this] {
        commitEdits();
        auto file = QFileDialog::getSaveFileName(this, T("Eksport JSON dla buzzpack"), {}, T("JSON (*.json)"));
        if (!file.isEmpty()) {
            if (!file.endsWith(".json", Qt::CaseInsensitive))
                file += ".json";
            studio.saveFile(QUrl::fromLocalFile(file), true);
        }
    });
    menu->addAction(T("Zmień nazwę paczki…"), this, &MainWindow::renamePack);
    menu->addSeparator();
    menu->addAction(T("Przykładowy projekt"), this, [this] {
        guard([this] { studio.newProject(true, studio.packLanguage()); });
    });
    auto *recover = menu->addAction(T("Odzyskaj autozapis"), this, [this] { guard([this] { studio.recover(); }); });
    menu->addAction(T("O aplikacji"), this, &MainWindow::showAbout);
    connect(menu, &QMenu::aboutToShow, this, [this, buildItem, recover, recoverMedia] {
        buildItem->setEnabled(studio.languageCount() > 0);
        recover->setEnabled(studio.recoveryAvailable());
        recoverMedia->setEnabled(studio.totalCount() > 0);
    });
    connect(more, &QPushButton::clicked, this, [more, menu] { menu->popup(more->mapToGlobal(QPoint(0, more->height()))); });
    for (auto *b : {languageButton, newButton, open, import, saveButton, buildButton, more}) {
        b->setMinimumHeight(38);
        row->addWidget(b);
        busyDisabled << b;
    }
    return hero;
}

QWidget *MainWindow::buildSidebar() {
    auto *side = new QFrame;
    side->setObjectName("sidebar");
    side->setFixedWidth(214);
    auto *col = new QVBoxLayout(side);
    col->setContentsMargins(16, 26, 16, 12);
    col->setSpacing(4);
    col->addWidget(label(T("TWOJA BIBLIOTEKA"), "section"));
    col->addSpacing(10);
    const QList<QPair<const char *, QString>> library{
        {"Wszystkie pytania", {}}, {"Z obrazkiem", "images"}, {"Z muzyką", "music"},
        {"Z lektorem", "audio"}, {"Szkice", "drafts"}};
    for (const auto &[title, key] : library) {
        auto *b = button({}, "filter");
        b->setCheckable(true);
        b->setProperty("kind", key);
        b->setAccessibleName(T(title));
        auto *inner = new QHBoxLayout(b);
        inner->setContentsMargins(12, 0, 10, 0);
        auto *name = label(T(title));
        name->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *count = label({}, "small");
        count->setObjectName("count");
        count->setAttribute(Qt::WA_TransparentForMouseEvents);
        inner->addWidget(name, 1);
        inner->addWidget(count);
        b->setMinimumHeight(36);
        connect(b, &QPushButton::clicked, this, [this, key] {
            commitEdits();
            kindFilter = key;
            categoryFilter.clear();
            applyFilter();
        });
        filterButtons << b;
        col->addWidget(b);
    }
    col->addSpacing(14);
    col->addWidget(divider());
    col->addSpacing(14);
    col->addWidget(label(T("KATEGORIE"), "section"));
    categories = new QListWidget;
    categories->setObjectName("categories");
    categories->setCursor(Qt::PointingHandCursor);
    categories->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    categories->setTextElideMode(Qt::ElideRight);
    connect(categories, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        commitEdits();
        categoryFilter = item->data(Qt::UserRole).toString();
        applyFilter();
    });
    col->addWidget(categories, 1);
    auto *promo = new QFrame;
    promo->setObjectName("promo");
    auto *promoCol = new QVBoxLayout(promo);
    promoCol->setContentsMargins(13, 11, 13, 11);
    promoCol->setSpacing(6);
    auto *promoTitle = label(T("Zbuduj własny quiz"));
    promoTitle->setStyleSheet("font-weight:600;");
    promoCol->addWidget(promoTitle);
    auto *promoText = label(T("Dodaj pytania lub zaimportuj\nbibliotekę z KiP i Buzza."), "small");
    promoCol->addWidget(promoText);
    auto *formats = label("JSON · PAK · EDAT · PKG · ISO · CSO", "accent");
    formats->setStyleSheet("font-size:9px;");
    promoCol->addWidget(formats);
    col->addWidget(promo);
    col->addSpacing(10);
    col->addWidget(label("QUESTION STUDIO   /   " + QCoreApplication::applicationVersion(), "faint"));
    return side;
}

QWidget *MainWindow::buildList() {
    auto *panel = new QWidget;
    panel->setMinimumWidth(315);
    panel->setMaximumWidth(470);
    auto *col = new QVBoxLayout(panel);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(0);
    auto *head = new QVBoxLayout;
    head->setContentsMargins(22, 22, 22, 14);
    head->setSpacing(12);
    auto *titleRow = new QHBoxLayout;
    titleRow->addWidget(label(T("Pytania"), "heading"), 1);
    auto *add = button(T("+  Dodaj"), "primary");
    connect(add, &QPushButton::clicked, this, [this] {
        commitEdits();
        studio.addQuestion();
        setEditorTab(0);
    });
    busyDisabled << add;
    titleRow->addWidget(add);
    head->addLayout(titleRow);
    search = new QLineEdit;
    search->setPlaceholderText(T("Szukaj pytań i odpowiedzi…"));
    search->setClearButtonEnabled(true);
    connect(search, &QLineEdit::textChanged, this, [this] { applyFilter(); });
    head->addWidget(search);
    auto *countRow = new QHBoxLayout;
    countText = label({}, "small");
    countRow->addWidget(countText, 1);
    clearButton = button(T("Wyczyść"), "quiet");
    connect(clearButton, &QPushButton::clicked, this, [this] {
        categoryFilter.clear();
        kindFilter.clear();
        search->clear();
        applyFilter();
    });
    countRow->addWidget(clearButton);
    head->addLayout(countRow);
    col->addLayout(head);
    col->addWidget(divider());
    auto *stack = new QStackedWidget;
    stack->setObjectName("listStack");
    questionList = new QListView;
    questionList->setObjectName("questionList");
    questionList->setModel(studio.questions());
    auto *delegate = new QuestionDelegate(questionList);
    static QString chosen;
    delegate->currentId = &chosen;
    questionList->setItemDelegate(delegate);
    questionList->setMouseTracking(true);
    questionList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    questionList->setSelectionMode(QAbstractItemView::NoSelection);
    questionList->setUniformItemSizes(true);
    questionList->setCursor(Qt::PointingHandCursor);
    connect(questionList, &QListView::clicked, this, [this](const QModelIndex &index) {
        commitEdits();
        studio.select(index.data(QuestionModel::Uid).toString());
    });
    connect(&studio, &StudioController::selectionChanged, questionList, [this, list = questionList] {
        chosen = current()["id"].toString();
        list->viewport()->update();
    });
    chosen = current()["id"].toString();
    stack->addWidget(questionList);
    auto *empty = new QWidget;
    auto *emptyCol = new QVBoxLayout(empty);
    emptyCol->setContentsMargins(28, 0, 28, 0);
    emptyCol->addStretch();
    emptyTitle = label({}, "packTitle");
    emptyTitle->setStyleSheet("font-size:19px;");
    emptyTitle->setWordWrap(true);
    emptyText = label({}, "muted");
    emptyText->setWordWrap(true);
    auto *import = button(ImportWizard::tr("Importuj pytania"));
    import->setObjectName("emptyImportWizardButton");
    import->setProperty("primary", true);
    connect(import, &QPushButton::clicked, this, [this] { openImportWizard(); });
    busyDisabled << import;
    auto *example = button(T("Otwórz przykład"));
    example->setObjectName("exampleButton");
    connect(example, &QPushButton::clicked, this, [this] {
        guard([this] { studio.newProject(true, studio.packLanguage()); });
    });
    emptyCol->addWidget(emptyTitle);
    emptyCol->addWidget(emptyText);
    emptyCol->addWidget(import, 0, Qt::AlignLeft);
    emptyCol->addWidget(example, 0, Qt::AlignLeft);
    emptyCol->addStretch();
    stack->addWidget(empty);
    col->addWidget(stack, 1);
    const auto refreshEmpty = [this, stack, import, example] {
        stack->setCurrentIndex(studio.visibleCount() == 0 ? 1 : 0);
        const bool empty = studio.totalCount() == 0;
        import->setVisible(empty);
        example->setVisible(empty);
    };
    connect(&studio, &StudioController::filterChanged, stack, refreshEmpty);
    refreshEmpty();
    return panel;
}

QWidget *MainWindow::buildEditor() {
    auto *panel = new QWidget;
    panel->setMinimumWidth(500);
    auto *col = new QVBoxLayout(panel);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(0);
    auto *tabs = new QHBoxLayout;
    tabs->setContentsMargins(24, 18, 24, 12);
    tabs->setSpacing(3);
    const char *names[] = {"Edytor pytania", "Podgląd"};
    for (int i = 0; i < 2; ++i) {
        auto *tab = button(T(names[i]), "tab");
        tab->setCheckable(true);
        connect(tab, &QPushButton::clicked, this, [this, i] {
            commitEdits();
            setEditorTab(i);
        });
        tabButtons << tab;
        tabs->addWidget(tab);
    }
    tabs->addStretch();
    undoButton = button(QStringLiteral("↶"), "quiet");
    undoButton->setToolTip(T("Cofnij (Ctrl+Z)"));
    connect(undoButton, &QPushButton::clicked, this, [this] {
        commitEdits();
        studio.undo();
    });
    redoButton = button(QStringLiteral("↷"), "quiet");
    redoButton->setToolTip(T("Ponów (Ctrl+Shift+Z)"));
    connect(redoButton, &QPushButton::clicked, this, [this] {
        commitEdits();
        studio.redo();
    });
    tabs->addWidget(undoButton);
    tabs->addWidget(redoButton);
    col->addLayout(tabs);
    col->addWidget(divider());
    col->addWidget(buildReviewControls());

    editorPages = new QStackedWidget;
    // Editor.
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    auto *body = new QWidget;
    body->setObjectName("scrollBody");
    auto *form = new QVBoxLayout(body);
    form->setContentsMargins(26, 22, 26, 22);
    form->setSpacing(16);
    auto *top = new QHBoxLayout;
    readyChip = label({}, "ready");
    top->addWidget(readyChip);
    sourceText = label({}, "small");
    top->addWidget(sourceText, 1);
    auto *duplicate = button(T("Duplikuj"), "quiet");
    connect(duplicate, &QPushButton::clicked, this, [this] {
        commitEdits();
        studio.duplicateCurrent();
    });
    auto *remove = button(T("Usuń"), "danger");
    connect(remove, &QPushButton::clicked, this, &MainWindow::confirmDelete);
    top->addWidget(duplicate);
    top->addWidget(remove);
    form->addLayout(top);
    auto *availability = button({});
    availability->setObjectName("questionLanguages");
    connect(availability, &QPushButton::clicked, this, &MainWindow::openQuestionLanguages);
    form->addWidget(availability);
    form->addWidget(label(T("TREŚĆ PYTANIA"), "caption"));
    questionText = new QPlainTextEdit;
    questionText->setObjectName("questionText");
    questionText->setPlaceholderText(T("O co chcesz zapytać?"));
    questionText->setFixedHeight(108);
    questionText->setTabChangesFocus(true);
    questionText->installEventFilter(this);
    form->addWidget(questionText);
    auto *categoriesRow = new QGridLayout;
    categoriesRow->setHorizontalSpacing(14);
    auto *categoryHead = new QHBoxLayout;
    categoryHead->addWidget(label(T("KATEGORIA"), "caption"), 1);
    auto *ownCategories = button(T("Własne kategorie…"));
    ownCategories->setObjectName("ownCategoriesButton");
    connect(ownCategories, &QPushButton::clicked, this, &MainWindow::openPackCategories);
    categoryHead->addWidget(ownCategories);
    categoriesRow->addLayout(categoryHead, 0, 0);
    categoriesRow->addWidget(label(T("TRUDNOŚĆ"), "caption"), 0, 1);
    subjectCombo = new QComboBox;
    subjectCombo->setObjectName("subjectCombo");
    connect(subjectCombo, &QComboBox::activated, this, [this](int i) {
        const int id = subjectCombo->itemData(i).toInt();
        int sub = 0;
        for (const auto &s : subjects)
            if (s.id == id)
                sub = s.sub;
        for (const auto &value : studio.packCategories())
            if (!sub && value.toMap()["parent"].toInt() == id)
                sub = value.toMap()["id"].toInt();
        if (id)
            studio.updateCurrent({{"subject", id}, {"category", sub}, {"category_name", subjectCombo->itemText(i)}});
    });
    difficultyCombo = new QComboBox;
    difficultyCombo->addItems({T("Łatwe"), T("Średnie"), T("Trudne")});
    connect(difficultyCombo, &QComboBox::activated, this,
            [this](int i) { studio.updateCurrent({{"difficulty", i + 1}}); });
    categoriesRow->addWidget(subjectCombo, 1, 0);
    categoriesRow->addWidget(difficultyCombo, 1, 1);
    categoriesRow->setColumnStretch(0, 3);
    categoriesRow->setColumnStretch(1, 1);
    form->addLayout(categoriesRow);
    auto *subRow = new QHBoxLayout;
    subRow->addWidget(label(T("Podkategoria"), "small"));
    subCombo = new QComboBox;
    connect(subCombo, &QComboBox::activated, this, [this](int i) {
        const auto id = subCombo->itemData(i).toInt();
        if (id)
            studio.updateCurrent({{"category", id}});
    });
    subRow->addWidget(subCombo, 1);
    form->addLayout(subRow);
    roundCombo = new QComboBox;
    roundCombo->setObjectName("questionRound");
    roundCombo->addItem(T("Automatycznie"), QString());
    for (const auto *type : {"AllThatApply", "PointStealer", "TopRank", "FactOrFiction", "HigherLower",
                             "Globetrotter", "Rollover", "Virus", "PicturePerfect",
                             "TuneWarp", "WatchIt", "NameThatTune", "NameThatArtist"})
        roundCombo->addItem(studio::pack::classicTitle(type, i18n.language()), QString(type));
    connect(roundCombo, &QComboBox::activated, this, [this](int i) {
        commitEdits();
        studio.updateCurrent({{"round_type", roundCombo->itemData(i)}});
    });
    subRow->addWidget(roundCombo);
    factExplanation = new QLineEdit;
    factExplanation->setPlaceholderText(T("Wyjaśnienie po odpowiedzi"));
    connect(factExplanation, &QLineEdit::editingFinished, this, [this] {
        if (loading) return;
        const auto mode = current()["round_type"].toString();
        if (mode == "Globetrotter" || mode == "Rollover")
            studio.updateCurrent({{"topic", factExplanation->text()}});
        else if (mode == "FactOrFiction")
            studio.updateCurrent({{"explanation", factExplanation->text()}});
    });
    form->addWidget(factExplanation);

    auto *alsoInRow = new QWidget;
    alsoInRow->setObjectName("alsoInRow");
    auto *alsoRow = new QHBoxLayout(alsoInRow);
    alsoRow->setContentsMargins(0, 0, 0, 0);
    alsoRow->setSpacing(6);
    alsoRow->addWidget(label(T("Również w"), "small"));
    auto *alsoInAdd = button(T("+ Kategoria"));
    alsoInAdd->setObjectName("addAlsoInCategory");
    alsoInAdd->setToolTip(T("Dodaj pytanie także do innej kategorii."));
    auto *alsoMenu = new QMenu(alsoInAdd);
    alsoInAdd->setMenu(alsoMenu);
    connect(alsoMenu, &QMenu::aboutToShow, this, [this, alsoMenu] {
        alsoMenu->clear();
        const auto q = current();
        const auto own = studio.packCategories();
        QSet<QPair<int, int>> taken{qMakePair(q["subject"].toInt(), q["category"].toInt())};
        const auto existing = q["also_in"].toList();
        for (const auto &value : existing) {
            const auto pair = value.toMap();
            taken.insert(qMakePair(pair["subject"].toInt(), pair["category"].toInt()));
        }
        QVector<QPair<int, QString>> subjectList;
        for (const auto &subject : subjects)
            subjectList << qMakePair(subject.id, T(subject.name));
        for (const auto &value : own)
            if (!value.toMap()["parent"].toInt())
                subjectList << qMakePair(value.toMap()["id"].toInt(), value.toMap()["name"].toString());
        for (const auto &[subject, subjectName] : subjectList) {
            QVector<QPair<int, QString>> children;
            for (const auto &[id, name] : subcategories(subject))
                children << qMakePair(id, T(name));
            for (const auto &value : own)
                if (value.toMap()["parent"].toInt() == subject)
                    children << qMakePair(value.toMap()["id"].toInt(), value.toMap()["name"].toString());
            if (children.isEmpty())
                continue;
            auto *menu = alsoMenu->addMenu(subjectName);
            for (const auto &[child, childName] : children) {
                auto *action = menu->addAction(childName);
                action->setEnabled(!taken.contains(qMakePair(subject, child)));
                connect(action, &QAction::triggered, this, [this, existing, subject, child] {
                    commitEdits();
                    auto list = existing;
                    list << QVariantMap{{"subject", subject}, {"category", child}};
                    studio.updateCurrent({{"also_in", list}});
                });
            }
        }
    });
    alsoRow->addWidget(alsoInAdd);
    alsoRow->addStretch(1);
    form->addWidget(alsoInRow);
    alsoInList = new QVBoxLayout;
    alsoInList->setSpacing(4);
    form->addLayout(alsoInList);
    auto *answersHead = new QHBoxLayout;
    answersHead->addWidget(label(T("ODPOWIEDZI"), "caption"), 1);
    answerHint = label({}, "faint");
    answersHead->addWidget(answerHint);
    form->addLayout(answersHead);
    for (int i = 0; i < 4; ++i) {
        auto *row = new QFrame;
        row->setObjectName("answer");
        row->setMinimumHeight(49);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(2, 6, 10, 6);
        line->setSpacing(10);
        auto *bar = new QFrame;
        bar->setFixedSize(4, 31);
        bar->setStyleSheet(QString("background:%1;border-radius:2px;border:0;").arg(answerColors[i].name()));
        line->addWidget(bar);
        auto *letter = label(QString(QChar('A' + i)));
        letter->setStyleSheet(QString("color:%1;font-weight:bold;").arg(answerColors[i].name()));
        line->addWidget(letter);
        auto *edit = new QLineEdit;
        edit->setObjectName("answerText");
        edit->setPlaceholderText(T("Wpisz odpowiedź"));
        connect(edit, &QLineEdit::editingFinished, this, [this, edit, i] {
            if (!loading && edit->text() != current()["answers"].toList().value(i).toString())
                studio.updateCurrent({{"answer_index", i}, {"answer_text", edit->text()}});
        });
        line->addWidget(edit, 1);
        auto *picture = button(T("+ obrazek"), "quiet");
        picture->setObjectName(QString("answerPicture%1").arg(i));
        picture->setIconSize(QSize(54, 32));
        connect(picture, &QPushButton::clicked, this, [this, i] {
            commitEdits();
            const auto file = QFileDialog::getOpenFileName(this, T("Wybierz obrazek"), {},
                                                           T("Obrazki (*.png *.jpg *.jpeg *.bmp *.gif)"));
            if (!file.isEmpty())
                studio.updateCurrent({{"answer_image_index", i}, {"answer_image", file}});
        });
        line->addWidget(picture);
        answerPictures << picture;
        auto *removePicture = button(QStringLiteral("×"), "quiet");
        removePicture->setToolTip(T("Usuń obrazek"));
        connect(removePicture, &QPushButton::clicked, this, [this, i] {
            commitEdits();
            studio.updateCurrent({{"answer_image_index", i}, {"answer_image", QString()}});
        });
        line->addWidget(removePicture);
        removeAnswerPictures << removePicture;
        auto *radio = new QCheckBox;
        radio->setObjectName(QString("correctAnswer%1").arg(i));
        radio->setToolTip(T("Poprawna odpowiedź"));
        connect(radio, &QCheckBox::clicked, this, [this, i](bool on) {
            commitEdits();
            const auto q = current();
            int mask = 1 << q["correct_index"].toInt();
            for (const auto &v : q["correct_indices"].toList())
                mask |= 1 << v.toInt();
            mask = on ? mask | (1 << i) : mask & ~(1 << i);
            if (on && (!q["answer_images"].toList().isEmpty() ||
                       (!q["round_type"].toString().isEmpty() && q["round_type"] != "AllThatApply")))
                mask = 1 << i;
            if (mask)
                studio.updateCurrent({{"correct_mask", mask}});
            else
                correctButtons[i]->setChecked(true);
        });
        line->addWidget(radio);
        answerEdits << edit;
        correctButtons << radio;
        answerRows << row;
        form->addWidget(row);
    }
    form->addWidget(divider());
    form->addWidget(label(T("MEDIA"), "caption"));
    auto *shared = button(T("Współdzielone multimedia…"));
    shared->setObjectName("sharedMedia");
    connect(shared, &QPushButton::clicked, this, [this, shared] {
        commitEdits();
        const auto q = current();
        const auto localMedia = q["localMedia"].toMap();
        const auto sharedMedia = q["shared_media"].toMap();
        QMenu menu(this);
        const QPair<QString, QString> fields[] = {{"image", T("OBRAZ")}, {"video", T("WIDEO")},
                                                  {"music", T("Muzyka")}, {"speech", T("Lektor pytania")}};
        for (const auto &[field, name] : fields) {
            auto *asset = menu.addMenu(name);
            auto *share = asset->addAction(T("Użyj bieżącego pliku we wszystkich wersjach"), this,
                                           [this, field] { studio.setSharedMedia(field, true); });
            share->setEnabled(localMedia.contains(field));
            const auto path = sharedMedia.value(field).toString();
            if (!path.isEmpty())
                asset->addAction(T("Usuń wspólny plik „%1”").arg(fileName(path)), this,
                                 [this, field] { studio.setSharedMedia(field, false); });
        }
        menu.exec(shared->mapToGlobal(QPoint(0, shared->height())));
    });
    form->addWidget(shared);
    auto *imageRow = new QHBoxLayout;
    imageRow->setSpacing(12);
    imageButton = new QPushButton;
    imageButton->setObjectName("quiet");
    imageButton->setFixedSize(100, 68);
    imageButton->setIconSize(QSize(94, 62));
    imageButton->setCursor(Qt::PointingHandCursor);
    imageButton->setStyleSheet("QPushButton{background:#222239;border:1px solid #40405c;border-radius:7px;}");
    auto chooseImage = [this] {
        commitEdits();
        const auto file = QFileDialog::getOpenFileName(this, T("Wybierz obrazek"), {},
                                                       T("Obrazki (*.png *.jpg *.jpeg *.bmp *.gif)"));
        if (!file.isEmpty())
            studio.updateCurrent({{"image", QUrl::fromLocalFile(file).toString()}});
    };
    connect(imageButton, &QPushButton::clicked, this, chooseImage);
    imageRow->addWidget(imageButton);
    auto *imageCol = new QVBoxLayout;
    imageName = label({});
    imageCol->addWidget(imageName);
    imageCol->addWidget(label(T("Obraz zachowuje swoje proporcje"), "faint"));
    auto *imageButtons = new QHBoxLayout;
    imageThumb = label({}); // Holds the "Add/Change picture" text of the button below.
    imageThumb->hide();
    auto *imageChange = button({});
    imageChange->setObjectName("imageChange");
    connect(imageChange, &QPushButton::clicked, this, chooseImage);
    imageRemove = button(T("Usuń"), "quiet");
    connect(imageRemove, &QPushButton::clicked, this, [this] { studio.updateCurrent({{"image", QString()}}); });
    imageButtons->addWidget(imageChange);
    imageButtons->addWidget(imageRemove);
    imageButtons->addStretch();
    imageCol->addLayout(imageButtons);
    imageRow->addLayout(imageCol, 1);
    form->addLayout(imageRow);
    auto *speechRow = new QHBoxLayout;
    speechName = label({}, "small");
    speechRow->addWidget(speechName, 1);
    auto *tts = button(T("Generuj głos"));
    connect(tts, &QPushButton::clicked, this, &MainWindow::openTts);
    auto *audio = button(T("Importuj…"));
    audio->setObjectName("importSpeech");
    connect(audio, &QPushButton::clicked, this, [this] {
        commitEdits();
        const auto file = QFileDialog::getOpenFileName(this, T("Wybierz nagranie"), {},
                                                       T("Audio (*.wav *.mp3 *.ogg *.flac *.rsf *.wem)"));
        if (!file.isEmpty())
            studio.updateCurrent({{"speech", QUrl::fromLocalFile(file).toString()}});
    });
    speechPlay = button(T("Odtwórz"));
    speechPlay->setObjectName("previewSpeech");
    connect(speechPlay, &QPushButton::clicked, this, [this] { previewMedia("speech", T("Lektor pytania")); });
    busyDisabled << speechPlay;
    // Mod refined-media: save the clip for editing in any audio tool.
    speechExport = button(T("Eksportuj…"));
    speechExport->setObjectName("exportSpeech");
    connect(speechExport, &QPushButton::clicked, this, [this] { exportCurrentClip(false); });
    speechRemove = button(QStringLiteral("×"), "quiet");
    connect(speechRemove, &QPushButton::clicked, this, [this] { studio.updateCurrent({{"speech", QString()}}); });
    for (auto *b : {tts, audio, speechPlay, speechExport, speechRemove})
        speechRow->addWidget(b);
    auto *videoRow = new QHBoxLayout;
    videoName = label({}, "small");
    videoRow->addWidget(videoName, 1);
    auto *video = button(T("Dodaj wideo"));
    connect(video, &QPushButton::clicked, this, [this] {
        commitEdits();
        const auto file = QFileDialog::getOpenFileName(this, T("Wybierz film"), {},
                                                       T("Wideo (*.mp4 *.mkv *.webm *.avi *.mov *.m4v *.mpg)"));
        if (!file.isEmpty())
            studio.updateCurrent({{"video", QUrl::fromLocalFile(file).toString()}});
    });
    videoPlay = button(T("Odtwórz"));
    videoPlay->setObjectName("previewVideo");
    connect(videoPlay, &QPushButton::clicked, this, [this] { previewMedia("video", T("WIDEO"), true); });
    busyDisabled << videoPlay;
    videoRemove = button(QStringLiteral("×"), "quiet");
    connect(videoRemove, &QPushButton::clicked, this, [this] { studio.updateCurrent({{"video", QString()}}); });
    for (auto *b : {video, videoPlay, videoRemove})
        videoRow->addWidget(b);
    form->addLayout(videoRow);
    mediaUpscaleRow = new QWidget;
    auto *upscaleRow = new QHBoxLayout(mediaUpscaleRow);
    upscaleRow->setContentsMargins(0, 0, 0, 0);
    mediaUpscaleHint = label({}, "accent");
    mediaUpscaleHint->setWordWrap(true);
    upscaleRow->addWidget(mediaUpscaleHint, 1);
    mediaUpscaleButton = button(studio::upscaleText("Popraw jakość mediów…"));
    mediaUpscaleButton->setObjectName("upscaleQuestionMedia");
    connect(mediaUpscaleButton, &QPushButton::clicked, this, [this] {
        openMediaUpscale(studio::UpscaleScope::Current, {}, this);
    });
    busyDisabled << mediaUpscaleButton;
    upscaleRow->addWidget(mediaUpscaleButton);
    form->addWidget(mediaUpscaleRow);
    decodeMediaButton = button(T("Zdekoduj media źródłowe"));
    connect(decodeMediaButton, &QPushButton::clicked, this, [this] {
        commitEdits();
        if (!studio::configuredMediaFfmpeg().isEmpty() || chooseMediaFfmpeg())
            studio.decodeSourceMedia();
    });
    busyDisabled << decodeMediaButton;
    form->addWidget(decodeMediaButton);
    mediaNote = label(T("Źródło zawiera media Buzza. Zachowano ich oryginalne odwołania."), "faint");
    mediaNote->setWordWrap(true);
    form->addWidget(mediaNote);
    musicNote = label(T("Muzyka"), "small");
    auto *musicRow = new QHBoxLayout;
    musicRow->addWidget(musicNote, 1);
    musicPlay = button(T("Odtwórz"));
    musicPlay->setObjectName("previewMusic");
    connect(musicPlay, &QPushButton::clicked, this, [this] { previewMedia("music", T("Muzyka")); });
    busyDisabled << musicPlay;
    // Mod refined-media: add, change, export and remove the music clip like the other media.
    musicAdd = button(T("Dodaj muzykę"));
    musicAdd->setObjectName("addMusic");
    connect(musicAdd, &QPushButton::clicked, this, [this] {
        commitEdits();
        const auto file = QFileDialog::getOpenFileName(this, T("Wybierz muzykę"), {},
                                                       T("Audio (*.wav *.mp3 *.ogg *.flac *.rsf *.wem)").replace("*.flac", "*.flac *.m4a *.aac *.opus"));
        if (!file.isEmpty())
            studio.updateCurrent({{"music", QUrl::fromLocalFile(file).toString()}});
    });
    musicExport = button(T("Eksportuj…"));
    musicExport->setObjectName("exportMusic");
    connect(musicExport, &QPushButton::clicked, this, [this] { exportCurrentClip(true); });
    musicRemove = button(QStringLiteral("×"), "quiet");
    connect(musicRemove, &QPushButton::clicked, this, [this] { studio.updateCurrent({{"music", QString()}}); });
    musicRemove->setObjectName("removeMusic");
    busyDisabled << musicAdd << musicRemove << musicExport;
    for (auto *b : {musicAdd, musicPlay, musicExport, musicRemove})
        musicRow->addWidget(b);
    form->addLayout(musicRow);
    voiceTools = new QWidget;
    auto *voiceToolsRow = new QHBoxLayout(voiceTools);
    voiceToolsRow->setContentsMargins(0, 0, 0, 0);
    pronounceSummary = label({}, "small");
    pronounceSummary->setObjectName("pronounceSummary");
    voiceToolsRow->addWidget(pronounceSummary, 1);
    auto *pronounceButton = button(QCoreApplication::translate("HostVoice", "Wymowa…"));
    pronounceButton->setObjectName("editPronounceButton");
    connect(pronounceButton, &QPushButton::clicked, this, &MainWindow::openQuestionPronounce);
    busyDisabled << pronounceButton;
    auto *hostVoiceButton = button(QCoreApplication::translate("HostVoice", "Głos hosta…"));
    hostVoiceButton->setObjectName("openHostVoiceButton");
    connect(hostVoiceButton, &QPushButton::clicked, this, [this] { openHostVoice(); });
    busyDisabled << hostVoiceButton;
    voiceToolsRow->addWidget(pronounceButton);
    voiceToolsRow->addWidget(hostVoiceButton);
    form->addWidget(voiceTools);
    voiceTools->setVisible(advancedStudio);
    form->addWidget(label(T("Lektor pytania"), "caption"));
    form->addLayout(speechRow);
    issues = label({}, "issues");
    issues->setWordWrap(true);
    form->addWidget(issues);
    idText = label({}, "faint");
    form->addWidget(idText);
    form->addStretch();
    scroll->setWidget(body);
    editorPages->addWidget(scroll);
    // Preview.
    auto *previewWidget = new PreviewWidget;
    previewWidget->question = [this] { return current(); };
    preview = previewWidget;
    editorPages->addWidget(preview);
    // Nothing selected.
    emptyState = new QWidget;
    auto *emptyCol = new QVBoxLayout(emptyState);
    emptyCol->addStretch();
    auto *emptyBox = new QWidget;
    emptyBox->setFixedWidth(330);
    auto *emptyInner = new QVBoxLayout(emptyBox);
    auto *emptyIcon = new QLabel;
    emptyIcon->setPixmap(QIcon(":/studio.png").pixmap(56, 56));
    emptyInner->addWidget(emptyIcon);
    auto *emptyHeading = label(T("Miejsce na dobre pytania"), "packTitle");
    emptyHeading->setStyleSheet("font-size:24px;");
    emptyHeading->setWordWrap(true);
    emptyInner->addWidget(emptyHeading);
    auto *emptyInfo = label(T("Wybierz pytanie z biblioteki, żeby zmienić treść, odpowiedzi i media. Wszystko "
                              "pozostaje na Twoim komputerze."),
                            "muted");
    emptyInfo->setWordWrap(true);
    emptyInner->addWidget(emptyInfo);
    emptyCol->addWidget(emptyBox, 0, Qt::AlignHCenter);
    emptyCol->addStretch();
    editorPages->addWidget(emptyState);
    col->addWidget(editorPages, 1);
    mediaSetupButton = button(T("Zapowiedzi, muzyka i głosy pytań…"), "quiet");
    mediaSetupButton->setObjectName("mediaSetupButton");
    col->addWidget(mediaSetupButton);
    connect(mediaSetupButton, &QPushButton::clicked, this, [this] {
        openExportDialog();
        for (auto *setup : findChildren<QCheckBox *>("buildMediaSetup"))
            if (setup->isVisible()) setup->setChecked(true);
    });
    warningBar = new QFrame;
    warningBar->setObjectName("warningBar");
    warningBar->setFixedHeight(44);
    auto *warn = new QHBoxLayout(warningBar);
    warn->setContentsMargins(20, 0, 10, 0);
    warningText = label({});
    warningText->setStyleSheet("color:#ffcf63;background:transparent;");
    warn->addWidget(warningText, 1);
    importWarningsButton = button(T("Pokaż"), "quiet");
    connect(importWarningsButton, &QPushButton::clicked, this, &MainWindow::showWarnings);
    warn->addWidget(importWarningsButton);
    recoverMediaButton = button(T("Odzyskaj media z gry"));
    recoverMediaButton->setObjectName("recoverSourceMedia");
    connect(recoverMediaButton, &QPushButton::clicked, this, [this] {
        if (studio.hasRecoverableSourceMedia())
            recoverSourceMedia();
        else
            showUnresolvedMedia(mediaRecoveryErrors);
    });
    warn->addWidget(recoverMediaButton);
    col->addWidget(warningBar);
    return panel;
}

QWidget *MainWindow::buildFooter() {
    auto *footer = new QFrame;
    footer->setObjectName("footer");
    footer->setFixedHeight(34);
    auto *row = new QHBoxLayout(footer);
    row->setContentsMargins(22, 0, 22, 0);
    row->setSpacing(9);
    auto *dot = new QLabel(QStringLiteral("●"));
    dot->setStyleSheet("color:#8ddeb2;font-size:8px;");
    row->addWidget(dot);
    statusText = label(studio.status(), "small");
    row->addWidget(statusText, 1);
    footerCount = label({}, "faint");
    row->addWidget(footerCount);
    return footer;
}

void MainWindow::buildOverlay(QWidget *root) {
    overlay = new QWidget(root);
    overlay->setObjectName("overlay");
    overlay->setAttribute(Qt::WA_StyledBackground);
    auto *col = new QVBoxLayout(overlay);
    col->addStretch();
    auto *box = new QWidget;
    box->setFixedWidth(560);
    auto *inner = new QVBoxLayout(box);
    inner->setSpacing(15);
    overlayText = label(studio.status(), "overlayText");
    overlayText->setWordWrap(true);
    overlayText->setAlignment(Qt::AlignCenter);
    inner->addWidget(overlayText);
    overlayProgress = new QProgressBar;
    overlayProgress->setRange(0, 100);
    overlayProgress->setTextVisible(false);
    inner->addWidget(overlayProgress);
    overlayCancel = button(T("Anuluj"));
    connect(overlayCancel, &QPushButton::clicked, this, [this] {
        if (studio.sourceMediaRecoveryActive()) {
            buildAfterMediaRecovery = false;
            studio.cancelSourceMediaRecovery();
        } else
            studio.cancelBuild();
    });
    inner->addWidget(overlayCancel, 0, Qt::AlignHCenter);
    col->addWidget(box, 0, Qt::AlignHCenter);
    col->addStretch();
    overlay->hide();
}

void MainWindow::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    if (overlay)
        overlay->setGeometry(centralWidget()->rect());
}

void MainWindow::refreshContent() {
    if (!packTitle)
        return;
    if (!reviewLanguage.isEmpty() && (reviewLanguage != studio.packLanguage() || studio.totalCount() == 0))
        clearBuildReview();
    packTitle->setText(studio.packTitle());
    packTitle->setToolTip(studio.packTitle().toHtmlEscaped());
    languageButton->setText(studio.packLanguage().toUpper());
    footerCount->setText("UTF-8   ·   " + QString::number(studio.totalCount()) + T(" pytań   ·   ") +
#ifdef Q_OS_WIN
                         "Windows");
#else
                         "Linux");
#endif
    const int counts[] = {studio.languageCount(), studio.imageCount(), studio.musicCount(), studio.audioCount(), -1};
    for (int i = 0; i < filterButtons.size(); ++i)
        if (auto *count = filterButtons[i]->findChild<QLabel *>("count"))
            count->setText(counts[i] >= 0 ? QString::number(counts[i]) : QString());
    categories->clear();
    for (const auto &value : studio.categories()) {
        const auto c = value.toMap();
        auto *item = new QListWidgetItem(QStringLiteral("•  %1   %2").arg(c["name"].toString()).arg(c["count"].toInt()));
        item->setData(Qt::UserRole, c["name"]);
        item->setToolTip(c["name"].toString());
        categories->addItem(item);
        if (c["name"].toString() == categoryFilter)
            item->setSelected(true);
    }
    countText->setText(QString::number(studio.visibleCount()) + T(" pytań") +
                       (categoryFilter.isEmpty() ? QString() : " · " + categoryFilter));
    clearButton->setVisible(!search->text().isEmpty() || !categoryFilter.isEmpty() || !kindFilter.isEmpty());
    emptyTitle->setText(studio.totalCount() == 0 ? T("Twój quiz zaczyna się tutaj") : T("Brak pasujących pytań"));
    emptyText->setText(studio.totalCount() == 0
                           ? T("Dodaj pierwsze pytanie albo otwórz gotową bibliotekę. Możesz też poznać edytor "
                               "na przykładowej paczce.")
                           : T("Zmień wyszukiwanie lub wybierz inną kategorię."));
    const auto warnings = studio.importWarnings();
    const bool needsMedia = studio.hasUnresolvedSourceMedia();
    warningBar->setVisible(needsMedia || !warnings.isEmpty());
    warningText->setText(warnings.isEmpty() ? T("Pytania wymagają mediów.")
                                           : T("Uwagi importu (") + QString::number(warnings.size()) + ")");
    importWarningsButton->setVisible(!warnings.isEmpty());
    recoverMediaButton->setVisible(needsMedia);
    if (needsMedia)
        recoverMediaButton->setText(studio.hasRecoverableSourceMedia() ? T("Odzyskaj media z gry")
                                                                      : T("Pytania wymagające mediów"));
    mediaSetupButton->setVisible(studio.totalCount() > 0);
    buildButton->setEnabled(!studio.busy() && studio.languageCount() > 0);
    refreshFilterButtons();
    refreshHistory();
}

void MainWindow::refreshFilterButtons() {
    for (auto *b : filterButtons)
        b->setChecked(categoryFilter.isEmpty() && b->property("kind").toString() == kindFilter);
}

void MainWindow::refreshHistory() {
    if (!saveState)
        return;
    setWindowTitle((studio.dirty() ? QStringLiteral("● ") : QString()) + studio.packTitle() +
                   QStringLiteral(" — Buzz! Question Studio"));
    saveState->setText(studio.dirty() ? T("Niezapisane zmiany")
                       : studio.projectPath().isEmpty() ? T("Projekt lokalny")
                                                        : T("Wszystkie zmiany zapisane"));
    saveState->setObjectName(studio.dirty() ? "dirty" : "small");
    restyle(saveState);
    undoButton->setEnabled(studio.canUndo() && !studio.busy());
    redoButton->setEnabled(studio.canRedo() && !studio.busy());
}

void MainWindow::refreshSelection() {
    if (!questionText)
        return;
    const auto q = current();
    const bool has = q.contains("id");
    const bool reviewing = refreshBuildReview(q["id"].toString());
    editorPages->setCurrentIndex(has ? editorTab : 2);
    if (!has)
        return;
    loading = true;
    const auto question = q["question"].toString();
    if (questionText->toPlainText() != question)
        questionText->setPlainText(question);
    const auto answers = q["answers"].toList();
    const bool rank = q["round_type"] == "TopRank";
    const bool fact = q["round_type"] == "FactOrFiction";
    const bool binary = fact || q["round_type"] == "HigherLower";
    const auto kind = q["round_type"].toString();
    roundCombo->setCurrentIndex(std::max(0, roundCombo->findData(kind)));
    const bool choice = kind == "Globetrotter" || kind == "Rollover";
    const bool reveal = kind == "Virus" || kind == "PicturePerfect" || studio::isMusicRound(kind);
    factExplanation->setVisible(fact || choice);
    factExplanation->setPlaceholderText(fact ? T("Wyjaśnienie po odpowiedzi") :
        kind == "Globetrotter" ? T("Kraj lub miasto") : T("Kategoria"));
    factExplanation->setText(q[choice ? "topic" : "explanation"].toString());
    answerHint->setText(choice || reveal ? studio::pack::classicTitle(kind, i18n.language()) : rank ? T("Wysoko notowani – ustaw poprawną kolejność")
                             : fact ? T("Fakt czy fikcja – wybierz jedną odpowiedź")
                             : binary ? T("Przegrany odpada – A po lewej, B po prawej")
                                      : T("Zaznacz wszystkie poprawne odpowiedzi"));
    for (int i = 0; i < 4; ++i) {
        const auto text = answers.value(i).toString();
        if (answerEdits[i]->text() != text)
            answerEdits[i]->setText(text);
        const auto indices = q["correct_indices"].toList();
        const bool correct = q["correct_index"].toInt() == i || indices.contains(i);
        answerRows[i]->setVisible(!binary || i < 2);
        answerPictures[i]->setVisible(!rank && !binary && !choice && !reveal);
        correctButtons[i]->setVisible(!rank);
        answerEdits[i]->setToolTip(rank ? T("Wysoko notowani – wpisz odpowiedzi w poprawnej kolejności.")
                                         : q["explanation"].toString());
        correctButtons[i]->setChecked(correct);
        const auto path = q["answer_images"].toList().value(i).toString();
        answerPictures[i]->setIcon(path.isEmpty() ? QIcon() : QIcon(path));
        answerPictures[i]->setText(path.isEmpty() ? T("+ obrazek") : QString());
        answerPictures[i]->setToolTip(path.isEmpty() ? T("Wybierz obrazek") : path);
        removeAnswerPictures[i]->setVisible(!path.isEmpty());
        answerRows[i]->setProperty("correct", !rank && correct);
        restyle(answerRows[i]);
    }
    // Quiz World subjects, then the project's own.
    const auto own = studio.packCategories();
    fillCategorySubjects(subjectCombo, own);
    const int subject = q["subject"].toInt() ? subjectCombo->findData(q["subject"].toInt()) : -1;
    subjectCombo->setCurrentIndex(subject);
    if (subject < 0)
        subjectCombo->setPlaceholderText(q["category_name"].toString().isEmpty() ? T("Wybierz kategorię")
                                                                                 : q["category_name"].toString());
    difficultyCombo->setCurrentIndex(std::clamp(q.value("difficulty", 2).toInt(), 1, 3) - 1);
    fillCategoryChildren(subCombo, q["subject"].toInt(), own);
    subCombo->setPlaceholderText(T("Zachowaj kategorię źródłową"));
    subCombo->setCurrentIndex(subCombo->findData(q["category"].toInt()));
    while (auto *item = alsoInList->takeAt(0)) {
        if (auto *widget = item->widget())
            widget->deleteLater();
        delete item;
    }
    {
        const auto categoryText = [&own](int id) {
            for (const auto &value : own)
                if (value.toMap()["id"].toInt() == id)
                    return value.toMap()["name"].toString();
            return T(studio::categoryName(id).toUtf8().constData());
        };
        const auto pairs = q["also_in"].toList();
        for (int i = 0; i < pairs.size(); ++i) {
            const auto pair = pairs[i].toMap();
            auto *chip = button(categoryText(pair["subject"].toInt()) + QStringLiteral(" › ") +
                                    categoryText(pair["category"].toInt()) + QStringLiteral("  ×"),
                                "quiet");
            chip->setToolTip(T("Usuń pytanie z tej kategorii"));
            connect(chip, &QPushButton::clicked, this, [this, pairs, i] {
                commitEdits();
                auto list = pairs;
                list.removeAt(i);
                studio.updateCurrent({{"also_in", list}});
            });
            alsoInList->addWidget(chip);
        }
    }
    auto problems = q["problems"].toStringList();
    const bool canRecoverVideo = q["canRecoverVideo"].toBool();
    if (canRecoverVideo) {
        const auto missing = QCoreApplication::translate(
            "Document", "Pytanie korzysta z nierozwiązanych mediów z gry. Przypisz obrazek lub film.");
        if (problems.removeAll(missing))
            problems << T("Kliknij Odtwórz przy wideo, aby odzyskać je z gry.");
    }
    readyChip->setText(problems.isEmpty() ? T("GOTOWE") : T("DO UZUPEŁNIENIA"));
    readyChip->setObjectName(problems.isEmpty() ? "ready" : "todo");
    restyle(readyChip);
    readyChip->setVisible(!reviewing);
    sourceText->setText(q["sourceLabel"].toString().isEmpty() ? T("Własne") : q["sourceLabel"].toString());
    QStringList rounds;
    for (const auto &value : q["source_rounds"].toList()) {
        const auto round = value.toMap()["round"].toString();
        if (!rounds.contains(round))
            rounds << round;
    }
    sourceText->setToolTip(rounds.join('\n'));
    const auto included = q["included_languages"].toStringList();
    if (auto *availability = questionText->parentWidget()->findChild<QPushButton *>("questionLanguages"))
        availability->setText(included.isEmpty() ? T("Dostępność: wszystkie wersje")
                                                  : T("Dostępność: %1").arg(included.join(", ")));
    const auto localMedia = q["localMedia"].toMap();
    const auto mediaLabel = [&](const char *field) {
        const auto name = fileName(q.value(field).toString());
        return localMedia.contains(field) ? name : T("%1 (wspólny plik)").arg(name);
    };
    const auto image = q["image"].toString();
    imageName->setText(image.isEmpty() ? T("Brak obrazu") : mediaLabel("image"));
    imageName->setToolTip(image);
    QImageReader reader(image);
    reader.setAutoTransform(true);
    const auto picture = image.isEmpty() ? QImage() : reader.read();
    imageButton->setIcon(picture.isNull() ? QIcon() : QIcon(QPixmap::fromImage(picture)));
    imageButton->setText(picture.isNull() ? T("+ obrazek") : QString());
    if (auto *change = imageButton->parentWidget()->findChild<QPushButton *>("imageChange"))
        change->setText(image.isEmpty() ? T("Dodaj obrazek") : T("Zmień obrazek"));
    imageRemove->setVisible(localMedia.contains("image"));
    const auto speech = q["speech"].toString();
    const bool canRecoverNarration = q["canRecoverNarration"].toBool();
    speechName->setText(canRecoverNarration ? QString() :
                        speech.isEmpty() ? T("Brak nagrania lektora") : mediaLabel("speech"));
    speechName->setToolTip(speech);
    const int pronCount = q["pronounce"].toMap().size();
    const bool hasSay = !q["tts_text"].toString().trimmed().isEmpty();
    if (pronCount > 0 && hasSay)
        pronounceSummary->setText(
            QCoreApplication::translate("HostVoice", "Własny tekst lektora · reguły słów: %1").arg(pronCount));
    else if (pronCount > 0)
        pronounceSummary->setText(QCoreApplication::translate("HostVoice", "Reguły wymowy słów: %1").arg(pronCount));
    else if (hasSay)
        pronounceSummary->setText(QCoreApplication::translate("HostVoice", "Własny tekst lektora ustawiony"));
    else
        pronounceSummary->setText(QCoreApplication::translate("HostVoice", "Domyślna wymowa pytania"));
    speechExport->setVisible(!speech.isEmpty() && QFileInfo(speech).isFile());
    speechPlay->setVisible(!speech.isEmpty() || canRecoverNarration);
    speechRemove->setVisible(localMedia.contains("speech"));
    const auto video = q["video"].toString();
    videoName->setText(canRecoverVideo ? T("WIDEO") : video.isEmpty() ? T("Brak filmu") : mediaLabel("video"));
    videoName->setToolTip(video);
    videoPlay->setVisible(!video.isEmpty() || canRecoverVideo);
    videoRemove->setVisible(localMedia.contains("video"));
    mediaUpscaleRow->setVisible(!picture.isNull() || !video.isEmpty());
    imageResolution = picture.size();
    const auto probe = video.isEmpty() ? QString() : studio::mediaProbeExecutable(studio::configuredMediaFfmpeg());
    if (video != probedVideo || probe != videoProbeTool) {
        probedVideo = video;
        videoProbeTool = probe;
        videoResolution = {};
        if (!probe.isEmpty()) {
            auto *watcher = new QFutureWatcher<QSize>(this);
            connect(watcher, &QFutureWatcher<QSize>::finished, this, [this, watcher, video, probe] {
                if (video == probedVideo && probe == videoProbeTool) {
                    videoResolution = watcher->result();
                    refreshUpscaleHint();
                }
                watcher->deleteLater();
            });
            watcher->setFuture(QtConcurrent::run([video, probe] { return studio::mediaResolution({video, true}, probe); }));
        }
    }
    refreshUpscaleHint();
    mediaNote->setVisible(!canRecoverVideo && !q["source_media"].toList().isEmpty());
    const auto music = q["music"].toString();
    const bool hasMusicClip = q["hasMusicClip"].toBool();
    musicNote->setText(T("Muzyka") + QStringLiteral(": ") +
                       (hasMusicClip                ? fileName(music)
                        : q["usesMusic"].toBool() ? QCoreApplication::translate("Document",
                                                                                "Brakuje klipu muzycznego do pytania.")
                                                  : T("Brak muzyki")));
    musicNote->setToolTip(music);
    musicAdd->setText(music.isEmpty() ? T("Dodaj muzykę") : T("Zmień muzykę"));
    musicNote->setVisible(true);
    musicPlay->setVisible(hasMusicClip || q["canRecoverMusic"].toBool());
    musicExport->setVisible(hasMusicClip);
    musicRemove->setVisible(!music.isEmpty());
    decodeMediaButton->setVisible(q["canDecodeSourceMedia"].toBool() && !canRecoverVideo);
    issues->setText(problems.join('\n'));
    issues->setVisible(!reviewing && !problems.isEmpty());
    idText->setText("ID  " + q["id"].toString());
    preview->update();
    loading = false;
}

void MainWindow::refreshUpscaleHint() {
    const auto size = studio::isLowResolution(videoResolution) ? videoResolution : imageResolution;
    const bool low = studio::isLowResolution(size);
    mediaUpscaleHint->setText(low ? studio::upscaleText("Niska rozdzielczość · %1 × %2 px").arg(size.width()).arg(size.height())
                                  : QString());
}

void MainWindow::refreshBusy() {
    if (!overlay)
        return;
    const bool busy = studio.busy();
    overlay->setGeometry(centralWidget()->rect());
    overlay->setVisible(busy);
    overlay->raise();
    overlayText->setText(studio.status());
    const bool recovering = studio.sourceMediaRecoveryActive();
    overlayProgress->setVisible(studio.buildActive() || recovering);
    overlayProgress->setValue(recovering ? studio.sourceMediaRecoveryPercent() : studio.buildProgress());
    overlayCancel->setVisible(studio.buildActive() || recovering);
    for (auto *b : busyDisabled)
        b->setEnabled(!busy);
    mediaSetupButton->setEnabled(!busy);
    buildButton->setEnabled(!busy && studio.languageCount() > 0);
    editorPages->setEnabled(!busy);
    refreshHistory();
}

void MainWindow::applyFilter() {
    studio.setFilter(search->text(), categoryFilter, kindFilter);
    refreshFilterButtons();
    clearButton->setVisible(!search->text().isEmpty() || !categoryFilter.isEmpty() || !kindFilter.isEmpty());
}

void MainWindow::setEditorTab(int tab) {
    editorTab = tab;
    for (int i = 0; i < tabButtons.size(); ++i)
        tabButtons[i]->setChecked(i == tab);
    if (editorPages)
        editorPages->setCurrentIndex(current().contains("id") ? tab : 2);
    if (preview)
        preview->update();
}

void MainWindow::commitEdits() {
    if (loading || !questionText || !current().contains("id"))
        return;
    const auto q = current();
    if (questionText->toPlainText() != q["question"].toString())
        studio.updateCurrent({{"question", questionText->toPlainText()}});
    const auto answers = q["answers"].toList();
    for (int i = 0; i < answerEdits.size(); ++i)
        if (answerEdits[i]->text() != answers.value(i).toString())
            studio.updateCurrent({{"answer_index", i}, {"answer_text", answerEdits[i]->text()}});
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == questionText && event->type() == QEvent::FocusOut)
        commitEdits();
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::guard(const std::function<void()> &action) {
    commitEdits();
    if (studio.busy())
        return;
    if (!studio.dirty()) {
        action();
        return;
    }
    QMessageBox box(importWizard && importWizard->isVisible() ? static_cast<QWidget *>(importWizard.data()) : this);
    box.setWindowTitle(T("Zapisać zmiany?"));
    box.setText(T("Bieżąca paczka zawiera niezapisane zmiany."));
    auto *cancel = box.addButton(T("Anuluj"), QMessageBox::RejectRole);
    auto *discard = box.addButton(T("Pomiń"), QMessageBox::DestructiveRole);
    auto *keep = box.addButton(T("Zapisz"), QMessageBox::AcceptRole);
    keep->setObjectName("primary");
    box.setDefaultButton(keep);
    box.exec();
    if (box.clickedButton() == discard)
        action();
    else if (box.clickedButton() == keep)
        save(action);
    Q_UNUSED(cancel)
}

void MainWindow::newPack() {
    guard([this] { studio.newProject(); });
}

void MainWindow::save(const std::function<void()> &done) {
    commitEdits();
    if (studio.projectPath().isEmpty()) {
        saveAs(done);
        return;
    }
    if (studio.saveFile() && done)
        done();
}

void MainWindow::saveAs(const std::function<void()> &done) {
    commitEdits();
    auto *parent = importWizard && importWizard->isVisible() ? static_cast<QWidget *>(importWizard.data()) : this;
    auto file = QFileDialog::getSaveFileName(parent, T("Zapisz projekt"), studio.projectPath(),
                                             T("Projekt Question Studio (*.buzz.json)"));
    if (file.isEmpty())
        return;
    if (!file.endsWith(".buzz.json", Qt::CaseInsensitive))
        file += file.endsWith(".buzz", Qt::CaseInsensitive) ? ".json" : ".buzz.json";
    if (studio.saveFile(QUrl::fromLocalFile(file)) && done)
        done();
}

void MainWindow::chooseProject() {
    if (studio.busy())
        return;
    const auto filter = ImportWizard::tr("Projekty Question Studio") + " (*.buzz.json *.buzzproject);;" +
                        ImportWizard::sourceFilter();
    const auto file = QFileDialog::getOpenFileName(this, T("Otwórz bibliotekę"), studio.projectPath(), filter);
    if (file.isEmpty())
        return;
    if (file.endsWith(".buzz.json", Qt::CaseInsensitive) || file.endsWith(".buzzproject", Qt::CaseInsensitive))
        guard([this, file] { studio.openFile(QUrl::fromLocalFile(file)); });
    else
        openImportWizard(file, false);
}

void MainWindow::openImportWizard(const QString &sourcePath, bool preferAppend) {
    if (studio.busy() || (importWizard && importWizard->isVisible()))
        return;
    commitEdits();
    auto *wizard = new ImportWizard(studio, preferAppend, [this](const auto &action) { guard(action); }, this);
    importWizard = wizard;
    wizard->setSourcePath(sourcePath);
    connect(wizard, &ImportWizard::assignCategoriesRequested, this, [this, wizard] {
        openImportedCategories(true, wizard);
    });
    connect(wizard, &ImportWizard::upscaleMediaRequested, this, [this, wizard](const QString &language) {
        openMediaUpscale(studio::UpscaleScope::LastImport, language, wizard);
    });
    connect(wizard, &ImportWizard::recoverMediaRequested, this, [this, wizard](const QString &language) {
        const auto media = studio.sourceMediaStatus(language, true);
        if (media.visualRecoverable && studio::configuredMediaFfmpeg().isEmpty() && !chooseMediaFfmpeg(wizard) &&
            !media.musicRecoverable) {
            wizard->recoveryNotStarted();
            return;
        }
        studio.recoverSourceMedia(language, true);
    });
    connect(wizard, &ImportWizard::buildPackRequested, this, [this] {
        const auto needs = studio.mediaNeeds();
        if (needs["missing"].toInt() || !needs["rounds"].toStringList().isEmpty())
            mediaSetupButton->click();
        else
            openExportDialog();
    });
    showDialog(wizard);
}

void MainWindow::openMediaUpscale(studio::UpscaleScope scope, const QString &language, QWidget *parent) {
    commitEdits();
    studio::openMediaUpscaleDialog(studio, scope, language, parent, [this](QWidget *dialog) {
        return chooseMediaFfmpeg(dialog);
    });
}

void MainWindow::showDialog(QDialog *dialog) {
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    visibleDialog = dialog;
    dialog->open();
}

void MainWindow::showError(const QString &message) {
    auto *box = new QMessageBox(QMessageBox::Warning, T("Nie udało się wykonać operacji"), message, QMessageBox::NoButton,
                                this);
    box->addButton(T("OK"), QMessageBox::AcceptRole);
    showDialog(box);
}

void MainWindow::showWarnings() {
    auto *box = new QMessageBox(QMessageBox::Information, T("Uwagi importu"), studio.importWarnings().join("\n\n"),
                                QMessageBox::NoButton, this);
    box->addButton(T("OK"), QMessageBox::AcceptRole);
    showDialog(box);
}

void MainWindow::exportClips(bool music) {
    commitEdits();
    if (studio.busy())
        return;
    const auto title = music ? T("Fragmenty muzyczne") : T("Nagrania lektora");
    const auto folder = QFileDialog::getExistingDirectory(this, music ? T("Eksportuj fragmenty muzyczne…")
                                                                      : T("Eksportuj nagrania lektora…"));
    if (folder.isEmpty())
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto result = studio.exportClips(folder, music);
    QApplication::restoreOverrideCursor();
    if (!result.error.isEmpty()) {
        QMessageBox::warning(this, title, result.error);
        return;
    }
    if (result.exported + result.missing == 0) {
        QMessageBox::information(this, title, T("Brak pytań do eksportu."));
        return;
    }
    QMessageBox::information(
        this, title,
        T("Wyeksportowane klipy: %1\nPytania bez klipu: %2\nJęzyk pytań: %3\n\nKażda nazwa pliku kończy się "
          "identyfikatorem pytania w nawiasach kwadratowych. Nagraj lub edytuj klipy, zachowaj ten identyfikator "
          "i zaimportuj folder z powrotem. Lista pytań: %4")
            .arg(result.exported)
            .arg(result.missing)
            .arg(studio.packLanguage().toUpper(), QDir::toNativeSeparators(result.list)));
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void MainWindow::exportCurrentClip(bool music) {
    commitEdits();
    const auto question = current();
    const auto source = question.value(music ? "music" : "speech").toString();
    const QFileInfo info(source);
    if (source.isEmpty() || !info.isFile())
        return;
    // Game formats (RSF/WEM, ATRAC in WAV) are saved as 16-bit PCM WAV so any
    // audio editor opens them.
    QByteArray wave;
    auto suffix = info.suffix().toLower();
    if (studio::pack::needsEditableConversion(info.absoluteFilePath())) {
        if (studio::configuredMediaFfmpeg().isEmpty() && !chooseMediaFfmpeg())
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        try {
            wave = studio::pack::editableAudioWave(info.absoluteFilePath(), studio::configuredMediaFfmpeg());
        } catch (const std::exception &error) {
            QApplication::restoreOverrideCursor();
            QMessageBox::warning(this, music ? T("Fragmenty muzyczne") : T("Nagrania lektora"),
                                 QString::fromUtf8(error.what()));
            return;
        }
        QApplication::restoreOverrideCursor();
        suffix = QStringLiteral("wav");
    }
    // The suggested name ends with the question ID, as in the folder export, so
    // an edited clip can also come back through the folder import.
    QString start;
    for (const QChar c : question.value("question").toString().simplified().left(48))
        start += QStringLiteral("<>:\"/\\|?*[]").contains(c) || c.unicode() < 32 ? QChar(u' ') : c;
    auto id = question.value("id").toString();
    for (auto &c : id)
        if (QStringLiteral("<>:\"/\\|?*[] ").contains(c) || c.unicode() < 32)
            c = QLatin1Char('_');
    start = start.simplified();
    while (start.endsWith(QLatin1Char('.')))
        start.chop(1);
    const auto suggested = (start.isEmpty() ? QString() : start + QLatin1Char(' ')) + QLatin1Char('[') + id +
                           QStringLiteral("].") + suffix;
    auto file = QFileDialog::getSaveFileName(this, T("Eksportuj…"),
                                             QDir(QStandardPaths::writableLocation(QStandardPaths::MusicLocation))
                                                 .filePath(suggested),
                                             QStringLiteral("Audio (*.%1)").arg(suffix));
    if (file.isEmpty())
        return;
    if (!file.endsWith(QLatin1Char('.') + suffix, Qt::CaseInsensitive))
        file += QLatin1Char('.') + suffix;
    QSaveFile out(file);
    QFile clipSource(info.absoluteFilePath());
    if (wave.isEmpty() && clipSource.open(QIODevice::ReadOnly)) wave = clipSource.readAll();
    clipSource.close();
    const bool ok = !wave.isEmpty() && out.open(QIODevice::WriteOnly) &&
                    out.write(wave) == wave.size() && out.commit();
    if (!ok)
        QMessageBox::warning(this, music ? T("Fragmenty muzyczne") : T("Nagrania lektora"),
                             QCoreApplication::translate("Main", "Nie można zapisać %1.")
                                 .arg(QDir::toNativeSeparators(file)));
}

void MainWindow::importClips(bool music) {
    commitEdits();
    if (studio.busy())
        return;
    const auto title = music ? T("Fragmenty muzyczne") : T("Nagrania lektora");
    const auto folder = QFileDialog::getExistingDirectory(this, music ? T("Importuj fragmenty muzyczne…")
                                                                      : T("Importuj nagrania lektora…"));
    if (folder.isEmpty())
        return;
    const auto result = studio.importClips(folder, music);
    if (!result.error.isEmpty()) {
        QMessageBox::warning(this, title, result.error);
        return;
    }
    if (result.imported + result.unchanged == 0) {
        QMessageBox::information(this, title, T("W tym folderze nie ma plików audio pasujących do pytań projektu."));
        return;
    }
    QMessageBox::information(this, title,
                             T("Dołączone klipy: %1\nBez zmian: %2\nPliki bez pasującego pytania: %3\nJęzyk pytań: "
                               "%4\n\nImport można cofnąć.")
                                 .arg(result.imported)
                                 .arg(result.unchanged)
                                 .arg(result.unmatched)
                                 .arg(studio.packLanguage().toUpper()));
}


void MainWindow::recoverSourceMedia() {
    commitEdits();
    studio.recoverSourceMedia();
}

void MainWindow::previewMedia(const char *field, const QString &title, bool video) {
    commitEdits();
    const auto question = current();
    if (QByteArrayView(field) == "music" && question["canRecoverMusic"].toBool()) {
        studio.recoverCurrentMusic();
        return;
    }
    if (QByteArrayView(field) == "speech" && question["canRecoverNarration"].toBool()) {
        studio.recoverCurrentMusic(true);
        return;
    }
    if (video && question["canRecoverVideo"].toBool()) {
        if (!studio::configuredMediaFfmpeg().isEmpty() || chooseMediaFfmpeg())
            studio.decodeSourceMedia(true);
        return;
    }
    playMedia(question.value(field).toString(), title, video);
}

void MainWindow::playMedia(const QString &path, const QString &title, bool video) {
    if (path.isEmpty())
        return;
    auto ffmpeg = studio::configuredMediaFfmpeg();
    if (MediaPreviewDialog::needsConversion(path) && ffmpeg.isEmpty()) {
        if (!chooseMediaFfmpeg())
            return;
        ffmpeg = studio::configuredMediaFfmpeg();
    }
    showDialog(new MediaPreviewDialog(path, title, video, ffmpeg, this));
}

bool MainWindow::chooseMediaFfmpeg(QWidget *parent) {
    if (!parent)
        parent = this;
    if (!studio::configuredMediaFfmpeg().isEmpty())
        return browseMediaFfmpeg(parent);

    const auto installation = studio::ffmpegInstallation();
    QMessageBox setup(QMessageBox::Information, P("Silnik mediów (FFmpeg)"),
                      T("Do przetwarzania mediów potrzebny jest FFmpeg."), QMessageBox::NoButton, parent);
    setup.setObjectName("mediaFfmpegSetup");
    auto *browse = setup.addButton(P("Wybierz FFmpeg"), QMessageBox::ActionRole);
    auto *download = setup.addButton(T("Strona pobierania FFmpeg"), QMessageBox::ActionRole);
    auto *cancel = setup.addButton(T("Anuluj"), QMessageBox::RejectRole);
    setup.setEscapeButton(cancel);
    QPushButton *install = nullptr, *copy = nullptr;
    if (!installation.program.isEmpty()) {
        install = setup.addButton(T("Zainstaluj przez %1").arg(installation.manager), QMessageBox::AcceptRole);
        setup.setDefaultButton(install);
    } else if (!installation.terminalCommand.isEmpty()) {
        copy = setup.addButton(T("Kopiuj polecenie instalacji"), QMessageBox::ActionRole);
    }
    setup.exec();
    const auto *selected = setup.clickedButton();
    if (install && selected == install)
        return installMediaFfmpeg(installation, parent);
    if (selected == browse)
        return browseMediaFfmpeg(parent);
    if (selected == download)
        QDesktopServices::openUrl(QUrl("https://ffmpeg.org/download.html"));
    if (copy && selected == copy)
        copyFfmpegInstallCommand(parent, installation.terminalCommand);
    return false;
}

bool MainWindow::browseMediaFfmpeg(QWidget *parent) {
    if (!parent)
        parent = this;
    const auto file = QFileDialog::getOpenFileName(parent, P("Wybierz FFmpeg"), studio::configuredMediaFfmpeg());
    if (file.isEmpty())
        return false;
    if (!studio::verifyMediaFfmpeg(file)) {
        QMessageBox::warning(parent, P("Silnik mediów (FFmpeg)"), T("Wybierz działający plik wykonywalny FFmpeg."));
        return false;
    }
    QSettings().setValue("build/ffmpeg", file);
    return true;
}

bool MainWindow::installMediaFfmpeg(const studio::FfmpegInstallation &installation, QWidget *parent) {
    class InstallDialog final : public QDialog {
      public:
        using QDialog::QDialog;
        QProcess process;
        void reject() override {
            if (process.state() == QProcess::NotRunning)
                QDialog::reject();
        }
    } dialog(parent);
    dialog.setObjectName("mediaFfmpegInstall");
    dialog.setWindowTitle(P("Silnik mediów (FFmpeg)"));
    dialog.resize(560, 310);
    auto *column = new QVBoxLayout(&dialog);
    auto *status = label(T("Instalowanie FFmpeg przez %1…").arg(installation.manager));
    status->setWordWrap(true);
    column->addWidget(status);
    auto *progress = new QProgressBar;
    progress->setRange(0, 0);
    column->addWidget(progress);
    auto *log = new QPlainTextEdit;
    log->setReadOnly(true);
    log->setMaximumBlockCount(150);
    column->addWidget(log, 1);
    auto *buttons = new QDialogButtonBox;
    auto *browse = buttons->addButton(P("Wybierz FFmpeg"), QDialogButtonBox::ActionRole);
    auto *close = buttons->addButton(T("Zamknij"), QDialogButtonBox::RejectRole);
    QPushButton *copy = nullptr;
    if (!installation.terminalCommand.isEmpty()) {
        copy = buttons->addButton(T("Kopiuj polecenie instalacji"), QDialogButtonBox::ActionRole);
        copy->setEnabled(false);
        connect(copy, &QPushButton::clicked, &dialog, [&] {
            copyFfmpegInstallCommand(&dialog, installation.terminalCommand);
        });
    }
    browse->setEnabled(false);
    close->setEnabled(false);
    column->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(browse, &QPushButton::clicked, &dialog, [this, &dialog] {
        if (browseMediaFfmpeg(&dialog))
            dialog.accept();
    });
    auto &process = dialog.process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    const auto appendOutput = [&] {
        auto output = QString::fromLocal8Bit(process.readAll().right(16000)).replace('\r', '\n').trimmed();
        if (!output.isEmpty())
            log->appendPlainText(output);
    };
    const auto showFailure = [&](const QString &message) {
        status->setText(message);
        progress->hide();
        browse->setEnabled(true);
        close->setEnabled(true);
        if (copy)
            copy->setEnabled(true);
    };
    connect(&process, &QProcess::readyReadStandardOutput, &dialog, appendOutput);
    connect(&process, &QProcess::errorOccurred, &dialog, [&](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            log->appendPlainText(process.errorString());
            showFailure(T("Instalacja FFmpeg nie powiodła się."));
        }
    });
    connect(&process, &QProcess::finished, &dialog, [&](int code, QProcess::ExitStatus exitStatus) {
        appendOutput();
        if (exitStatus != QProcess::NormalExit || code != 0) {
            showFailure(T("Instalacja FFmpeg nie powiodła się."));
            return;
        }
        const auto ffmpeg = studio::findMediaFfmpeg();
        if (!studio::verifyMediaFfmpeg(ffmpeg)) {
            showFailure(T("Instalacja zakończona. Wybierz plik wykonywalny FFmpeg."));
            return;
        }
        QSettings().setValue("build/ffmpeg", ffmpeg);
        dialog.accept();
    });
    QTimer::singleShot(0, &dialog, [&] {
        process.start(installation.program, installation.arguments);
        process.closeWriteChannel();
    });
    return dialog.exec() == QDialog::Accepted;
}

void MainWindow::editReportedQuestion(const QString &id) {
    categoryFilter.clear();
    kindFilter.clear();
    search->clear();
    applyFilter();
    studio.select(id);
    setEditorTab(0);
    const auto *model = questionList->model();
    const auto matching = model->match(model->index(0, 0), QuestionModel::Uid, id, 1, Qt::MatchExactly);
    if (!matching.isEmpty())
        questionList->scrollTo(matching.first());
}

QWidget *MainWindow::buildReviewControls() {
    auto *panel = new QFrame;
    panel->setObjectName("buildReviewPanel");
    buildReviewPanel = panel;
    auto *column = new QVBoxLayout(panel);
    column->setContentsMargins(22, 10, 22, 10);
    auto *heading = new QHBoxLayout;
    buildReviewTitle = label({}, "accent");
    buildReviewTitle->setWordWrap(true);
    heading->addWidget(buildReviewTitle, 1);
    auto *back = button(P("Wróć do budowania"));
    back->setObjectName("resumeBuildAfterReview");
    connect(back, &QPushButton::clicked, this, &MainWindow::openExportDialog);
    heading->addWidget(back);
    column->addLayout(heading);
    buildReviewReason = label({}, "buildReviewReason");
    buildReviewReason->setTextFormat(Qt::PlainText);
    buildReviewReason->setWordWrap(true);
    column->addWidget(buildReviewReason);
    auto *navigation = new QHBoxLayout;
    previousReviewButton = button(P("Poprzednie pytanie"));
    nextReviewButton = button(P("Następne pytanie"));
    previousReviewButton->setObjectName("previousBuildIssue");
    nextReviewButton->setObjectName("nextBuildIssue");
    navigation->addWidget(previousReviewButton);
    navigation->addWidget(nextReviewButton);
    navigation->addStretch();
    column->addLayout(navigation);
    connect(previousReviewButton, &QPushButton::clicked, this, [this] { moveBuildReview(-1); });
    connect(nextReviewButton, &QPushButton::clicked, this, [this] { moveBuildReview(1); });
    panel->hide();
    return panel;
}

int MainWindow::nextReviewIndex(int index, int direction) const {
    for (int i = index + direction; i >= 0 && i < reviewQuestionIds.size(); i += direction)
        if (studio.hasQuestion(reviewQuestionIds.at(i)))
            return i;
    return -1;
}

bool MainWindow::refreshBuildReview(const QString &selectedId) {
    if (reviewQuestionIds.isEmpty()) {
        buildReviewPanel->hide();
        return false;
    }
    buildReviewPanel->show();
    const int currentIndex = reviewQuestionIds.indexOf(selectedId);
    if (currentIndex >= 0)
        reviewIndex = currentIndex;
    auto title = P("Pytania do poprawy");
    if (currentIndex >= 0)
        title += " · " + P("%1 z %2").arg(currentIndex + 1).arg(reviewQuestionIds.size());
    buildReviewTitle->setText(title);
    const auto reason = currentIndex < 0 ? QString() : studio.currentBuildProblem();
    buildReviewReason->setText(reason.isEmpty() ? P("Poprawione") : reason);
    buildReviewReason->setVisible(currentIndex >= 0);
    const int previousFrom = currentIndex < 0 ? reviewIndex + 1 : reviewIndex;
    previousReviewButton->setEnabled(nextReviewIndex(previousFrom, -1) >= 0);
    nextReviewButton->setEnabled(nextReviewIndex(reviewIndex, 1) >= 0);
    return currentIndex >= 0;
}

void MainWindow::moveBuildReview(int direction) {
    commitEdits();
    const int activeIndex = reviewQuestionIds.indexOf(current()["id"].toString());
    const int from = activeIndex < 0 && direction < 0 ? reviewIndex + 1 : reviewIndex;
    const int next = nextReviewIndex(from, direction);
    if (next >= 0)
        editReportedQuestion(reviewQuestionIds.at(next));
}

void MainWindow::clearBuildReview() {
    reviewQuestionIds.clear();
    reviewLanguage.clear();
    reviewIndex = -1;
    reviewBuildOptions.clear();
    if (buildReviewPanel)
        buildReviewPanel->hide();
}

void MainWindow::showBuildIssues(const QVector<studio::BuildQuestionIssue> &questionsToFix) {
    auto *dialog = new QDialog(this);
    dialog->setObjectName("buildIssuesDialog");
    dialog->setWindowTitle(P("Pytania do poprawy"));
    dialog->setMinimumWidth(550);
    dialog->resize(640, 360);
    auto *column = new QVBoxLayout(dialog);
    auto *list = new QListWidget;
    list->setObjectName("buildIssuesList");
    list->setAccessibleName(dialog->windowTitle());
    for (const auto &issue : questionsToFix) {
        const auto text = issue.text.simplified();
        list->addItem(text.isEmpty() ? issue.id : text);
    }
    column->addWidget(list, 1);
    auto *reason = label({}, "buildIssueDetails");
    reason->setTextFormat(Qt::PlainText);
    reason->setWordWrap(true);
    column->addWidget(reason);
    auto *buttons = new QDialogButtonBox;
    buttons->addButton(P("Wróć do budowania"), QDialogButtonBox::RejectRole);
    auto *edit = buttons->addButton(P("Otwórz w edytorze"), QDialogButtonBox::AcceptRole);
    edit->setObjectName("editBuildIssue");
    edit->setProperty("primary", true);
    column->addWidget(buttons);
    connect(list, &QListWidget::currentRowChanged, dialog, [reason, edit, questionsToFix](int row) {
        edit->setEnabled(row >= 0);
        reason->setText(row >= 0 ? questionsToFix.at(row).reason : QString());
    });
    const auto open = [this, dialog, list, questionsToFix] {
        const int row = list->currentRow();
        if (row < 0 || !dialog->isVisible())
            return;
        for (const auto &issue : questionsToFix)
            reviewQuestionIds << issue.id;
        reviewIndex = row;
        reviewLanguage = studio.packLanguage();
        dialog->accept();
        editReportedQuestion(questionsToFix.at(row).id);
    };
    connect(buttons, &QDialogButtonBox::accepted, dialog, open);
    connect(list, &QListWidget::itemActivated, dialog, open);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QDialog::rejected, this, &MainWindow::openExportDialog);
    list->setCurrentRow(0);
    showDialog(dialog);
    list->setFocus();
}

void MainWindow::showUnresolvedMedia(const QStringList &errors) {
    const auto questions = studio.unresolvedMediaQuestions();
    if (questions.isEmpty()) {
        if (!errors.isEmpty())
            showError(errors.mid(0, 5).join("\n\n"));
        return;
    }
    auto *dialog = new QDialog(this);
    dialog->setObjectName("unresolvedMediaDialog");
    dialog->setWindowTitle(T("Pytania wymagające mediów"));
    dialog->resize(650, 420);
    auto *column = new QVBoxLayout(dialog);
    auto *note = label(T("Wybierz pytanie, aby sprawdzić, których mediów brakuje (%1).").arg(questions.size()));
    note->setWordWrap(true);
    column->addWidget(note);
    auto *list = new QListWidget;
    for (const auto &value : questions) {
        const auto question = value.toMap();
        const auto id = question["id"].toString();
        const auto text = question["text"].toString().simplified();
        auto title = text.isEmpty() ? id : text;
        if (question["missingMusic"].toBool())
            title = T("Brak muzyki: %1").arg(title);
        auto *item = new QListWidgetItem(title, list);
        item->setData(Qt::UserRole, id);
        item->setToolTip(id);
    }
    column->addWidget(list, 1);
    const auto open = [this, dialog](QListWidgetItem *item) {
        if (!dialog->isVisible())
            return;
        const auto id = item->data(Qt::UserRole).toString();
        dialog->accept();
        editReportedQuestion(id);
    };
    connect(list, &QListWidget::itemClicked, dialog, open);
    connect(list, &QListWidget::itemActivated, dialog, open);
    if (!errors.isEmpty()) {
        auto *details = new QPlainTextEdit(errors.mid(0, 5).join("\n\n"));
        details->setReadOnly(true);
        details->setMaximumHeight(80);
        column->addWidget(details);
    }
    auto *buttons = new QDialogButtonBox;
    buttons->addButton(T("Zamknij"), QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    column->addWidget(buttons);
    showDialog(dialog);
}

void MainWindow::showAbout() {
    auto *box = new QMessageBox(
        QMessageBox::NoIcon, "Buzz! Question Studio " + QCoreApplication::applicationVersion(),
        T("Natywny edytor pytań dla Windows i Linux.\n\nImportuje JSON, KiP oraz pytania z gier Buzz! na PS2, PSP, "
          "PS3 (płyty, paczki i DLC z licencją .rap) i PS4. Generuje WAV przez głosy Windows lub eSpeak NG. Buduje "
          "paczki EDAT z wybraną wersją językową, obrazkami i dźwiękiem oraz instaluje je z kopią zapasową.\n\n"
          "Projekt to folder z plikiem .buzz.json i jego mediami; całość można wyeksportować jako .buzzproject."),
        QMessageBox::NoButton, this);
    box->setIconPixmap(QIcon(":/studio.png").pixmap(56, 56));
    box->addButton(T("OK"), QMessageBox::AcceptRole);
    showDialog(box);
}

void MainWindow::renamePack() {
    bool ok = false;
    const auto name =
        QInputDialog::getText(this, T("Nazwa paczki"),
                              T("Nazwa paczki w wersji %1 (każdy język ma własną):")
                                  .arg(languageLabel(studio.packLanguage())),
                              QLineEdit::Normal, studio.packTitle(), &ok);
    if (ok && !name.trimmed().isEmpty())
        studio.setPackTitle(name.trimmed());
}

void MainWindow::confirmDelete() {
    QMessageBox box(this);
    box.setWindowTitle(T("Usunąć pytanie?"));
    box.setText(T("Pytanie zostanie usunięte z tej paczki. Możesz cofnąć tę zmianę."));
    box.addButton(T("Anuluj"), QMessageBox::RejectRole);
    auto *remove = box.addButton(T("Usuń"), QMessageBox::AcceptRole);
    remove->setObjectName("danger");
    box.exec();
    if (box.clickedButton() == remove) {
        commitEdits();
        studio.deleteCurrent();
    }
}

void MainWindow::askLicense(const QUrl &source, bool append, const QString &contentId, const QString &message) {
    auto *box = new QMessageBox(QMessageBox::Information, T("Licencja paczki PS3"),
                                message + "\n\n" +
                                    T("Plik .rap znajdziesz w folderze exdata konsoli lub emulatora (np. "
                                      "dev_hdd0/home/00000001/exdata). Studio zapamięta jego położenie."),
                                QMessageBox::NoButton, this);
    box->setObjectName("licenseDialog");
    box->addButton(T("Anuluj"), QMessageBox::RejectRole);
    auto *choose = box->addButton(T("Wskaż plik .rap…"), QMessageBox::AcceptRole);
    choose->setObjectName("primary");
    connect(box, &QMessageBox::buttonClicked, this, [this, choose, source, append, contentId](QAbstractButton *b) {
        if (b != choose)
            return;
        const auto rap = QFileDialog::getOpenFileName(this, T("Wskaż plik licencji .rap"), {},
                                                      T("Licencja PS3 (*.rap *.RAP)"));
        if (rap.isEmpty())
            return;
        const auto error = studio.addLicense(contentId, QUrl::fromLocalFile(rap));
        if (!error.isEmpty())
            showError(error);
        else
            studio.prepareImport(source, append);
    });
    showDialog(box);
}

void MainWindow::showImportLanguages(const QVariantList &choices, const QString &preferred) {
    auto *dialog = new QDialog(this);
    dialog->setObjectName("importLanguageDialog");
    dialog->setWindowTitle(T("Wybierz język importu"));
    dialog->setMinimumWidth(500);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(12);
    col->addWidget(label(T("Języki wykryte w wybranym źródle:")));
    auto *combo = new QComboBox;
    combo->setObjectName("importLanguageCombo");
    for (const auto &value : choices)
        combo->addItem(value.toMap()["name"].toString(), value.toMap()["code"]);
    combo->setCurrentIndex(std::max(0, combo->findData(preferred)));
    col->addWidget(combo);
    for (const char *text : {"Pytania bez wybranego języka zostaną pominięte.",
                             "Import JSON zachowuje także pozostałe tłumaczenia. W paczkach Buzza wczytany zostanie "
                             "wybrany język; kolejne można zaimportować później."}) {
        auto *note = label(T(text), "muted");
        note->setWordWrap(true);
        col->addWidget(note);
    }
    auto *buttons = new QDialogButtonBox;
    buttons->addButton(T("Anuluj"), QDialogButtonBox::RejectRole);
    auto *ok = buttons->addButton(T("Importuj"), QDialogButtonBox::AcceptRole);
    ok->setObjectName("primary");
    col->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QDialog::accepted, this, [this, combo] { studio.finishImport(combo->currentData().toString()); });
    connect(dialog, &QDialog::rejected, &studio, &StudioController::cancelImport);
    showDialog(dialog);
}

void MainWindow::openQuestionLanguages() {
    commitEdits();
    const auto question = current();
    if (!question.contains("id"))
        return;
    const auto included = question["included_languages"].toStringList();
    auto *dialog = new QDialog(this);
    dialog->setWindowTitle(T("Dostępność pytania"));
    dialog->setObjectName("questionAvailabilityDialog");
    auto *layout = new QVBoxLayout(dialog);
    auto *all = new QCheckBox(T("Wszystkie wersje, także dodane w przyszłości"));
    all->setChecked(included.isEmpty());
    layout->addWidget(all);
    auto *languages = new QListWidget;
    for (const auto &value : studio.projectLanguages()) {
        const auto choice = value.toMap();
        const auto code = choice["code"].toString();
        auto *item = new QListWidgetItem(choice["name"].toString(), languages);
        item->setData(Qt::UserRole, code);
        item->setCheckState(included.contains(code) || (included.isEmpty() && code == studio.packLanguage())
                                ? Qt::Checked : Qt::Unchecked);
    }
    layout->addWidget(languages);
    auto *buttons = new QDialogButtonBox;
    auto *save = buttons->addButton(T("Zapisz"), QDialogButtonBox::AcceptRole);
    buttons->addButton(T("Anuluj"), QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    const auto checked = [languages] {
        QStringList codes;
        for (int i = 0; i < languages->count(); ++i)
            if (const auto *item = languages->item(i); item->checkState() == Qt::Checked)
                codes << item->data(Qt::UserRole).toString();
        return codes;
    };
    const auto refresh = [=] {
        languages->setEnabled(!all->isChecked());
        save->setEnabled(all->isChecked() || !checked().isEmpty());
    };
    connect(all, &QCheckBox::toggled, dialog, refresh);
    connect(languages, &QListWidget::itemChanged, dialog, refresh);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [=] {
        studio.setQuestionLanguages(all->isChecked() ? QStringList() : checked());
        dialog->accept();
    });
    refresh();
    showDialog(dialog);
}

void MainWindow::openProjectLanguages() {
    commitEdits();
    auto *dialog = new QDialog(this);
    dialog->setObjectName("projectLanguageDialog");
    dialog->setWindowTitle(T("Języki paczki"));
    dialog->setMinimumWidth(520);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(12);
    col->addWidget(label(T("Edytowana wersja pytań"), "muted"));
    auto *combo = new QComboBox;
    combo->setObjectName("projectLanguageCombo");
    auto fill = [this, combo] {
        combo->clear();
        for (const auto &value : studio.editingLanguageOptions())
            combo->addItem(value.toMap()["name"].toString(), value.toMap()["code"]);
        combo->setCurrentIndex(combo->findData(studio.packLanguage()));
    };
    fill();
    connect(&studio, &StudioController::contentChanged, combo, fill);
    connect(combo, &QComboBox::activated, this, [this, combo] { studio.setPackLanguage(combo->currentData().toString()); });
    col->addWidget(combo);
    auto *info = label(T("Każdy język ma własną treść, cztery odpowiedzi i nagranie. Brakujące tłumaczenia pozostają "
                         "szkicami. Zmiana języka interfejsu nie zmienia pytań."),
                       "muted");
    info->setWordWrap(true);
    col->addWidget(info);
    auto *other = new QLineEdit;
    other->setPlaceholderText(T("Inny kod języka, np. en-GB — Enter"));
    connect(other, &QLineEdit::returnPressed, this, [this, other] {
        studio.setPackLanguage(other->text());
        other->clear();
    });
    col->addWidget(other);
    auto *note = label(T("Eksport dla buzzpack zapisuje tylko aktualnie wybrany język. Projekt .buzz.json zachowuje "
                         "wszystkie wersje."),
                       "muted");
    note->setWordWrap(true);
    col->addWidget(note);
    auto *buttons = new QDialogButtonBox;
    buttons->addButton(T("Zamknij"), QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    col->addWidget(buttons);
    showDialog(dialog);
}

QString MainWindow::languageLabel(const QString &code) const {
    for (const auto &value : studio.projectLanguages())
        if (value.toMap()["code"].toString() == code)
            return value.toMap()["name"].toString();
    return code;
}

void MainWindow::openImportedCategories(bool latestOnly, QWidget *parent) {
    commitEdits();
    if (studio.busy())
        return;
    const auto sections = studio.importedSections(latestOnly);
    if (sections.isEmpty())
        return;
    auto *dialog = new QDialog(parent);
    dialog->setObjectName("importedCategoriesDialog");
    dialog->setWindowTitle(T("Przypisz kategorie działom gry"));
    dialog->setMinimumWidth(640);
    dialog->resize(680, 500);
    auto *column = new QVBoxLayout(dialog);
    column->addWidget(label(latestOnly ? T("Zakres: ostatni import") : T("Zakres: cały projekt"), "accent"));
    auto *hint = label(T("Wybierz dział gry i kategorię docelową. Wybór działu obejmuje także jego poddziały."), "muted");
    hint->setWordWrap(true);
    column->addWidget(hint);

    constexpr int nameRole = Qt::UserRole, gameRole = Qt::UserRole + 1, pathRole = Qt::UserRole + 2;
    auto *tree = new QTreeWidget;
    tree->setObjectName("importedCategorySections");
    tree->setAccessibleName(T("Dział źródłowy"));
    tree->setHeaderLabels({T("Dział źródłowy"), T("Pytania")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    auto child = [](QTreeWidgetItem *parent, const QString &name, const QString &shown) {
        for (int i = 0; i < parent->childCount(); ++i)
            if (parent->child(i)->data(0, nameRole).toString() == name)
                return parent->child(i);
        auto *item = new QTreeWidgetItem(parent, QStringList{shown});
        item->setData(0, nameRole, name);
        return item;
    };
    for (const auto &section : sections) {
        auto *game = child(tree->invisibleRootItem(), section.game, section.game);
        game->setFlags(game->flags() & ~Qt::ItemIsSelectable);
        auto *item = game;
        QStringList path;
        for (const auto &part : section.path) {
            path << part;
            item = child(item, part, part.isEmpty() ? T("Bez działu źródłowego") : part);
            item->setData(0, gameRole, section.game);
            item->setData(0, pathRole, path);
            item->setData(1, Qt::DisplayRole, item->data(1, Qt::DisplayRole).toInt() + section.questions);
        }
    }
    tree->sortItems(0, Qt::AscendingOrder);
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        tree->topLevelItem(i)->setExpanded(true);
    column->addWidget(tree, 1);

    const auto own = studio.packCategories();
    auto *form = new QFormLayout;
    auto *subject = new QComboBox;
    subject->setObjectName("importedCategorySubject");
    fillCategorySubjects(subject, own);
    subject->setPlaceholderText(T("Wybierz kategorię"));
    subject->setCurrentIndex(-1);
    form->addRow(T("Kategoria docelowa"), subject);
    auto *category = new QComboBox;
    category->setObjectName("importedCategoryChild");
    category->setPlaceholderText(T("Wybierz podkategorię"));
    category->setEnabled(false);
    form->addRow(T("Podkategoria docelowa"), category);
    column->addLayout(form);
    auto *note = label(T("Przypisanie zastąpi kategorię pytań z tego działu. Zmianę można cofnąć."), "muted");
    note->setWordWrap(true);
    column->addWidget(note);
    auto *feedback = label({}, "accent");
    feedback->setWordWrap(true);
    column->addWidget(feedback);
    auto *buttons = new QDialogButtonBox;
    buttons->addButton(T("Zamknij"), QDialogButtonBox::RejectRole);
    auto *apply = buttons->addButton(T("Przypisz kategorię (%1)").arg(0), QDialogButtonBox::ActionRole);
    apply->setObjectName("applyImportedCategory");
    apply->setProperty("primary", true);
    column->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    const auto refresh = [=] {
        const auto *item = tree->currentItem();
        const int count = item ? item->data(1, Qt::DisplayRole).toInt() : 0;
        apply->setText(T("Przypisz kategorię (%1)").arg(count));
        apply->setEnabled(count > 0 && category->currentData().toInt() > 0);
        feedback->clear();
    };
    connect(tree, &QTreeWidget::currentItemChanged, dialog, refresh);
    connect(subject, &QComboBox::currentIndexChanged, dialog, [=] {
        fillCategoryChildren(category, subject->currentData().toInt(), own);
        category->setEnabled(category->count() > 0);
        category->setCurrentIndex(category->count() == 1 ? 0 : -1);
        refresh();
    });
    connect(category, &QComboBox::currentIndexChanged, dialog, refresh);
    connect(apply, &QPushButton::clicked, dialog, [=] {
        const auto *item = tree->currentItem();
        if (!item)
            return;
        const int changes = studio.assignImportedSection(item->data(0, gameRole).toString(),
            item->data(0, pathRole).toStringList(), subject->currentData().toInt(),
            category->currentData().toInt(), subject->currentText(), latestOnly);
        feedback->setText(changes ? T("Pytania ze zmienioną kategorią: %1").arg(changes)
                                  : T("Te pytania mają już wybraną kategorię."));
    });
    tree->setCurrentItem(tree->topLevelItem(0)->child(0));
    showDialog(dialog);
}

void MainWindow::openPackCategories() {
    commitEdits();
    auto *dialog = new QDialog(this);
    dialog->setObjectName("packCategoriesDialog");
    dialog->setWindowTitle(T("Kategorie paczki"));
    dialog->setMinimumSize(680, 500);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(12);
    auto *info = label(T("Własne tematy (np. „Harry Potter”) i ich podkategorie trafią do paczki obok kategorii "
                         "Quiz World. Gracze zobaczą je przy wyborze kategorii. Każdy temat ma co najmniej jedną "
                         "podkategorię. Wpisz nazwy w każdym języku, w którym zbudujesz paczkę."),
                       "muted");
    info->setWordWrap(true);
    col->addWidget(info);
    QStringList codes, headers;
    const auto active = studio.packLanguage();
    for (const auto &value : studio.projectLanguages()) {
        // The edited language comes first.
        const bool first = value.toMap()["code"].toString() == active;
        codes.insert(first ? 0 : codes.size(), value.toMap()["code"].toString());
        headers.insert(first ? 0 : headers.size(), value.toMap()["name"].toString());
    }
    const int activeColumn = std::max(0, int(codes.indexOf(active)));
    auto *tree = new QTreeWidget;
    tree->setObjectName("packCategoriesTree");
    tree->setColumnCount(codes.size());
    tree->setHeaderLabels(headers);
    tree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked |
                          QAbstractItemView::EditKeyPressed);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setItemDelegate(new LimitedTextDelegate(tree));
    // New ids continue after the existing ones; the dialog owns the counter.
    auto nextId = std::make_shared<int>(10001);
    auto makeItem = [codes, nextId](int id, const QVariantMap &names) {
        auto *item = new QTreeWidgetItem;
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setData(0, Qt::UserRole, id);
        for (int i = 0; i < codes.size(); ++i)
            item->setText(i, names.value(codes[i]).toString());
        *nextId = std::max(*nextId, id + 1);
        return item;
    };
    QMap<int, QTreeWidgetItem *> subjectItems;
    for (const auto &value : studio.packCategories()) {
        const auto c = value.toMap();
        auto *item = makeItem(c["id"].toInt(), c["names"].toMap());
        if (const int parent = c["parent"].toInt(); parent && subjectItems.contains(parent)) {
            subjectItems[parent]->addChild(item);
        } else {
            tree->addTopLevelItem(item);
            subjectItems[c["id"].toInt()] = item;
        }
    }
    tree->expandAll();
    for (int i = 0; i < codes.size(); ++i)
        tree->setColumnWidth(i, std::max(160, 620 / std::max(1, int(codes.size()))));
    col->addWidget(tree, 1);
    auto *row = new QHBoxLayout;
    auto *addSubject = button(T("Nowy temat"));
    addSubject->setObjectName("addSubjectButton");
    auto *addSub = button(T("Nowa podkategoria"));
    addSub->setObjectName("addSubcategoryButton");
    auto *remove = button(T("Usuń"), "danger");
    const auto newSubject = T("Nowy temat"), general = T("Ogólne"), newSub = T("Nowa podkategoria");
    connect(addSubject, &QPushButton::clicked, dialog, [=] {
        auto *subject = makeItem(*nextId, {{active, newSubject}});
        subject->addChild(makeItem(*nextId, {{active, general}}));
        tree->addTopLevelItem(subject);
        subject->setExpanded(true);
        tree->setCurrentItem(subject, activeColumn);
        tree->editItem(subject, activeColumn);
    });
    connect(addSub, &QPushButton::clicked, dialog, [=] {
        auto *current = tree->currentItem();
        if (!current)
            return;
        auto *subject = current->parent() ? current->parent() : current;
        auto *sub = makeItem(*nextId, {{active, newSub}});
        subject->addChild(sub);
        subject->setExpanded(true);
        tree->setCurrentItem(sub, activeColumn);
        tree->editItem(sub, activeColumn);
    });
    connect(remove, &QPushButton::clicked, dialog, [tree] {
        auto *current = tree->currentItem();
        // A subject keeps at least one subcategory; removing the last one removes the subject.
        if (current && current->parent() && current->parent()->childCount() == 1)
            current = current->parent();
        delete current;
    });
    auto refreshButtons = [tree, addSub, remove] {
        addSub->setEnabled(tree->currentItem());
        remove->setEnabled(tree->currentItem());
    };
    connect(tree, &QTreeWidget::currentItemChanged, dialog, refreshButtons);
    refreshButtons();
    row->addWidget(addSubject);
    row->addWidget(addSub);
    row->addStretch(1);
    row->addWidget(remove);
    col->addLayout(row);
    auto *note = label(T("Do 40 znaków na nazwę. Pytania z usuniętego tematu wracają bez kategorii; zmianę można "
                         "cofnąć."),
                       "muted");
    note->setWordWrap(true);
    col->addWidget(note);
    auto *buttons = new QDialogButtonBox;
    buttons->addButton(T("Anuluj"), QDialogButtonBox::RejectRole);
    auto *ok = buttons->addButton(T("Zapisz kategorie"), QDialogButtonBox::AcceptRole);
    ok->setObjectName("primary");
    col->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [=] {
        auto names = [&](QTreeWidgetItem *item) {
            QVariantMap out;
            for (int i = 0; i < codes.size(); ++i)
                if (!item->text(i).simplified().isEmpty())
                    out[codes[i]] = item->text(i).simplified();
            return out;
        };
        const auto missing = T("Każda kategoria potrzebuje nazwy w edytowanym języku (%1).").arg(languageLabel(active));
        QVariantList subjectsList, subsList;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto *subject = tree->topLevelItem(i);
            const int id = subject->data(0, Qt::UserRole).toInt();
            if (subject->text(activeColumn).simplified().isEmpty())
                return showError(missing);
            subjectsList << QVariantMap{{"id", id}, {"parent", 0}, {"names", names(subject)}};
            for (int j = 0; j < subject->childCount(); ++j) {
                auto *sub = subject->child(j);
                if (sub->text(activeColumn).simplified().isEmpty())
                    return showError(missing);
                subsList << QVariantMap{{"id", sub->data(0, Qt::UserRole)}, {"parent", id}, {"names", names(sub)}};
            }
        }
        if (subjectsList.size() + subsList.size() > studio::maxPackCategories)
            return showError(T("Paczka może mieć najwyżej 499 kategorii własnych."));
        studio.setPackCategories(subjectsList + subsList);
        dialog->accept();
    });
    showDialog(dialog);
}

void MainWindow::openRoundPlans() {
    editRounds(false);
}

void MainWindow::editRounds(bool beforeBuild) {
    if (studio.busy())
        return;
    commitEdits();
    auto *dialog = new QDialog(this);
    dialog->setObjectName("roundPlansDialog");
    dialog->setWindowTitle(beforeBuild ? "1/2 · " + T("Plan rund") : T("Plan rund"));
    dialog->setMinimumSize(500, 380);
    auto *layout = new QVBoxLayout(dialog);
    auto *modes = new QTabBar;
    modes->setObjectName("roundPlanMode");
    modes->setAccessibleName(T("Tryb gry"));
    modes->setExpanding(false);
    modes->setTabData(modes->addTab(T("Solo")), "1p");
    modes->setTabData(modes->addTab(T("Do 4 graczy")), "4p");
    modes->setTabData(modes->addTab(T("Do 8 graczy")), "8p");
    layout->addWidget(modes);
    auto *extension = new QLabel(i18n.language() == "pl"
        ? "★ Wymaga moda Extended rounds dla 5–8 graczy"
        : "★ Requires the Extended rounds mod for 5–8 players");
    extension->setObjectName("roundExtensionHint");
    layout->addWidget(extension);

    auto *list = new QListWidget;
    list->setObjectName("roundPlanList");
    list->setAccessibleName(T("Plan rund"));
    auto *add = button(T("Dodaj rundę"));
    auto *remove = button(T("Usuń rundę"));
    auto *up = button(T("W górę"));
    auto *down = button(T("W dół"));
    add->setObjectName("roundPlanAdd");
    remove->setObjectName("roundPlanRemove");
    up->setObjectName("roundPlanMoveUp");
    down->setObjectName("roundPlanMoveDown");
    auto *items = new QHBoxLayout;
    items->addWidget(list, 1);
    auto *controls = new QVBoxLayout;
    controls->addWidget(add);
    controls->addWidget(remove);
    controls->addSpacing(8);
    controls->addWidget(up);
    controls->addWidget(down);
    controls->addStretch();
    items->addLayout(controls);
    layout->addLayout(items, 1);

    auto *type = new QComboBox;
    type->setObjectName("roundPlanType");
    auto *questionCount = new QSpinBox;
    questionCount->setObjectName("roundPlanQuestionCount");
    questionCount->setRange(0, studio::maxRoundQuestionCount);
    questionCount->setSpecialValueText(T("Domyślna"));
    auto *fields = new QFormLayout;
    fields->addRow(T("Typ rundy"), type);
    fields->addRow(T("Liczba pytań"), questionCount);
    layout->addLayout(fields);
    auto *settingsBox = new QWidget;
    settingsBox->setObjectName("roundPlanSettings");
    auto *settingsRow = new QHBoxLayout(settingsBox);
    settingsRow->setContentsMargins(0, 0, 0, 0);
    auto *kindsLabel = label(T("Pytania w rundzie"), "muted");
    kindsLabel->setToolTip(T("Rodzaje pytań, które ta runda może zadać. Domyślnie tak jak w grze."));
    settingsRow->addWidget(kindsLabel);
    QList<QPair<QCheckBox *, int>> settingBoxes;
    for (const auto &[text, flag, name] :
         {std::tuple{T("Tekst"), int(studio::RoundText), "roundPlanText"},
          std::tuple{T("Obrazki"), int(studio::RoundPicture), "roundPlanPicture"},
          std::tuple{T("Muzyka"), int(studio::RoundMusic), "roundPlanMusic"},
          std::tuple{T("Wideo"), int(studio::RoundVideo), "roundPlanVideo"},
          std::tuple{T("Stopniowe odpowiedzi"), int(studio::RoundGradual), "roundPlanGradual"}}) {
        auto *box = new QCheckBox(text);
        box->setObjectName(name);
        if (flag == studio::RoundGradual) {
            settingsRow->addSpacing(16);
            box->setToolTip(T("Odpowiedzi wpisują się stopniowo przez 10 sekund, a gracze mogą już odpowiadać."));
        }
        settingsRow->addWidget(box);
        settingBoxes << qMakePair(box, flag);
    }
    settingsRow->addStretch();
    layout->addWidget(settingsBox);
    auto *buttons = new QDialogButtonBox;
    auto *reset = buttons->addButton(T("Przywróć domyślne"), QDialogButtonBox::ResetRole);
    reset->setObjectName("roundPlanReset");
    buttons->addButton(T("Anuluj"), QDialogButtonBox::RejectRole);
    auto *save = buttons->addButton(T("Zapisz"), QDialogButtonBox::AcceptRole);
    save->setObjectName("primary");
    if (beforeBuild)
        save->setText(i18n.language() == "pl" ? "Dalej →" : "Next →");
    layout->addWidget(buttons);

    const auto plans = std::make_shared<studio::RoundPlans>(studio.roundPlans());
    const auto mode = [modes] { return modes->tabData(modes->currentIndex()).toString(); };
    const auto roundLabel = [](const studio::RoundPlanEntry &round) {
        const auto label = roundTypeLabel(round.type);
        auto text = round.questionCount == 0 ? label : QStringLiteral("%1 (%L2)").arg(label).arg(round.questionCount);
        if (studio::roundSettings(round) != studio::defaultRoundSettings(round.type))
            text += QStringLiteral(" · ") + T("własne ustawienia");
        return text;
    };
    const auto updateReset = [=] {
        reset->setEnabled(plans->value(mode()) != studio::defaultRoundPlans().value(mode()));
    };
    const auto updateSelection = [=] {
        const QSignalBlocker changingType(type), changingCount(questionCount);
        const int row = list->currentRow();
        const auto round = plans->value(mode()).value(row);
        type->setEnabled(row >= 0);
        type->setCurrentIndex(type->findData(round.type));
        questionCount->setEnabled(row >= 0);
        questionCount->setValue(round.questionCount);
        settingsBox->setVisible(mode() != "1p");
        const int settings = studio::roundSettings(round);
        for (const auto &[box, flag] : settingBoxes) {
            const QSignalBlocker changing(box);
            box->setEnabled(row >= 0);
            box->setChecked(row >= 0 && (settings & flag));
        }
        remove->setEnabled(row >= 0 && list->count() > 1);
        up->setEnabled(row > 0);
        down->setEnabled(row >= 0 && row + 1 < list->count());
        updateReset();
    };
    const auto loadMode = [=] {
        const QSignalBlocker changingList(list), changingType(type);
        type->clear();
        extension->setVisible(mode() == "8p");
        const QStringList extra{"PassTheBomb", "PieFight", "Eliminator", "PointStealerMix"};
        for (const auto &choice : studio::roundTypesForMode(mode())) {
            const bool needsMod = mode() == "8p" && extra.contains(choice);
            type->addItem(roundTypeLabel(choice) + (needsMod ? " ★" : ""), choice);
        }
        list->clear();
        for (const auto &round : plans->value(mode()))
            list->addItem(roundLabel(round));
        list->setCurrentRow(0);
        updateSelection();
    };
    connect(modes, &QTabBar::currentChanged, dialog, loadMode);
    connect(list, &QListWidget::currentRowChanged, dialog, updateSelection);
    connect(add, &QPushButton::clicked, dialog, [=] {
        const int row = list->currentRow();
        const int position = row >= 0 ? row + 1 : list->count();
        const int choice = row >= 0 ? type->currentIndex() : 0;
        const QSignalBlocker changingList(list);
        const studio::RoundPlanEntry round{type->itemData(choice).toString()};
        (*plans)[mode()].insert(position, round);
        list->insertItem(position, roundLabel(round));
        list->setCurrentRow(position);
        updateSelection();
    });
    connect(remove, &QPushButton::clicked, dialog, [=] {
        const int row = list->currentRow();
        if (row < 0 || list->count() <= 1)
            return;
        const QSignalBlocker changingList(list);
        (*plans)[mode()].removeAt(row);
        delete list->takeItem(row);
        list->setCurrentRow(std::min(row, list->count() - 1));
        updateSelection();
    });
    connect(type, &QComboBox::currentIndexChanged, dialog, [=](int index) {
        const int row = list->currentRow();
        if (row >= 0 && index >= 0) {
            auto &round = (*plans)[mode()][row];
            round.type = type->itemData(index).toString();
            round.settings = -1; // the new round type's own settings
            list->item(row)->setText(roundLabel(round));
            updateSelection();
        }
    });
    connect(questionCount, &QSpinBox::valueChanged, dialog, [=](int count) {
        const int row = list->currentRow();
        if (row >= 0) {
            auto &round = (*plans)[mode()][row];
            round.questionCount = count;
            list->item(row)->setText(roundLabel(round));
            updateReset();
        }
    });
    for (const auto &[box, flag] : settingBoxes)
        connect(box, &QCheckBox::toggled, dialog, [=, box = box, flag = flag](bool on) {
            const int row = list->currentRow();
            if (row < 0)
                return;
            auto &round = (*plans)[mode()][row];
            auto settings = studio::roundSettings(round);
            settings = on ? settings | flag : settings & ~flag;
            if (!(settings & studio::roundQuestionKinds)) { // at least one kind of question
                const QSignalBlocker changing(box);
                box->setChecked(true);
                return;
            }
            round.settings = settings;
            list->item(row)->setText(roundLabel(round));
            updateReset();
        });
    const auto move = [=](int offset) {
        const int row = list->currentRow(), destination = row + offset;
        if (row < 0 || destination < 0 || destination >= list->count())
            return;
        const QSignalBlocker changingList(list);
        (*plans)[mode()].swapItemsAt(row, destination);
        list->insertItem(destination, list->takeItem(row));
        list->setCurrentRow(destination);
        updateSelection();
    };
    connect(up, &QPushButton::clicked, dialog, [=] { move(-1); });
    connect(down, &QPushButton::clicked, dialog, [=] { move(1); });
    connect(reset, &QPushButton::clicked, dialog, [=] {
        (*plans)[mode()] = studio::defaultRoundPlans().value(mode());
        loadMode();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [this, plans, dialog, beforeBuild] {
        studio.setRoundPlans(*plans);
        dialog->accept();
        if (beforeBuild)
            QTimer::singleShot(0, this, &MainWindow::openExportDialog);
    });
    for (auto *button : {add, remove, up, down, reset})
        button->setAutoDefault(false);
    loadMode();
    showDialog(dialog);
    list->setFocus();
}

static QString voiceLicenseText() {
    const auto V = [](const char *text) { return QCoreApplication::translate("OmniVoice", text); };
    return V("Wagi OmniVoice są przeznaczone do użytku niekomercyjnego. Tokenizer Higgs Audio 2 ma osobną licencję.")
        .toHtmlEscaped() + QStringLiteral(
        " <a href=\"https://huggingface.co/k2-fsa/OmniVoice/blob/3fc979d1cd72492cd679c5ac2611e0d7ac047ba1/README.md#license\">OmniVoice</a>"
        " · <a href=\"https://huggingface.co/k2-fsa/OmniVoice/blob/3fc979d1cd72492cd679c5ac2611e0d7ac047ba1/audio_tokenizer/LICENSE\">Higgs Audio 2</a>");
}

static QString voiceDeviceSize(const QString &device) {
    return device.toUpper() + " ≈ " + QLocale().toString(device == "cpu" ? 7.3 : 11.5, 'f', 1) + " GB";
}

void MainWindow::openOmniVoice() {
    if (studio.busy())
        return;
    commitEdits();
    const auto V = [](const char *text) { return QCoreApplication::translate("OmniVoice", text); };
    auto *dialog = new QDialog(this);
    dialog->setObjectName("omniVoiceDialog");
    dialog->setWindowTitle(V("OmniVoice — lokalny lektor"));
    dialog->setMinimumWidth(640);
    auto *layout = new QVBoxLayout(dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);

    auto *python = new QLineEdit(studio::omniVoicePython());
    python->setObjectName("omniVoicePython");
    python->setReadOnly(true);
    auto *choosePython = button(V("Wybierz Python…"));
    auto *install = button(V("Zainstaluj OmniVoice") + QStringLiteral("…"), "primary");
    install->setObjectName("omniVoiceInstall");
    auto *runtime = new QHBoxLayout;
    runtime->addWidget(python, 1);
    runtime->addWidget(choosePython);
    form->addRow("Python", runtime);
    connect(choosePython, &QPushButton::clicked, dialog, [=] {
        const auto path = QFileDialog::getOpenFileName(dialog, V("Wybierz interpreter Python z zainstalowanym OmniVoice."),
                                                      python->text());
        if (!path.isEmpty()) {
            studio::setOmniVoicePython(path);
            python->setText(path);
        }
    });
    auto *setup = label(V("Pierwsza instalacja pobierze kilka GB. Potem generowanie działa offline."));
    setup->setWordWrap(true);
    form->insertRow(0, install, setup);

    const auto licenseText = voiceLicenseText();
    auto *licenseNotice = label(licenseText + "<br>" +
        V("Klonuj tylko głosy, na których klonowanie masz zgodę.").toHtmlEscaped(), "muted");
    licenseNotice->setTextFormat(Qt::RichText);
    licenseNotice->setOpenExternalLinks(true);
    licenseNotice->setWordWrap(true);
    form->addRow(licenseNotice);

    auto *language = new QComboBox;
    language->setObjectName("omniVoiceLanguage");
    for (const auto &choice : studio.editingLanguageOptions()) {
        const auto item = choice.toMap();
        language->addItem(item.value("name").toString(), item.value("code"));
    }
    language->setCurrentIndex(std::max(0, language->findData(studio.packLanguage())));
    form->addRow(T("Język pytań"), language);

    auto *reference = new QLineEdit;
    reference->setObjectName("omniVoiceReference");
    reference->setReadOnly(true);
    auto *fromGame = button(V("Użyj lektora z importu"));
    auto *fromFile = button(V("Wybierz nagranie…"));
    auto *recording = new QHBoxLayout;
    recording->addWidget(reference, 1);
    recording->addWidget(fromGame);
    recording->addWidget(fromFile);
    form->addRow(V("Nagranie referencyjne"), recording);
    auto *transcript = new QPlainTextEdit;
    transcript->setObjectName("omniVoiceTranscript");
    transcript->setFixedHeight(64);
    form->addRow(V("Transkrypcja nagrania"), transcript);
    auto *voicePermission = new QCheckBox(V("Mam zgodę na klonowanie tego głosu."));
    voicePermission->setObjectName("omniVoicePermission");
    form->addRow(voicePermission);
    auto *speech = new QPlainTextEdit;
    speech->setObjectName("omniVoiceText");
    speech->setFixedHeight(85);
    form->addRow(V("Tekst do przeczytania"), speech);
    auto *profileSave = button(V("Zapisz profil"));
    profileSave->setObjectName("omniVoiceSaveProfile");
    auto *listen = button(V("Odsłuchaj próbkę"));
    listen->setObjectName("omniVoicePreview");
    auto *generate = button(V("Generuj dla pytania"));
    generate->setObjectName("omniVoiceGenerate");
    auto *batch = button(V("Uzupełnij brakującego lektora (%1)").arg(0), "primary");
    batch->setObjectName("omniVoiceBatch");
    auto *actions = new QGridLayout;
    actions->addWidget(profileSave, 0, 0);
    actions->addWidget(listen, 0, 1);
    actions->addWidget(generate, 1, 0);
    actions->addWidget(batch, 1, 1);
    layout->addLayout(actions);
    auto *status = label(QString(), "muted");
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *progress = new QProgressBar;
    progress->hide();
    layout->addWidget(progress);
    auto *buttons = new QDialogButtonBox;
    auto *close = buttons->addButton(T("Zamknij"), QDialogButtonBox::RejectRole);
    auto *cancel = buttons->addButton(T("Anuluj"), QDialogButtonBox::ActionRole);
    cancel->hide();
    layout->addWidget(buttons);

    const auto code = [language] { return language->currentData().toString(); };
    const auto draft = [=] { return studio::VoiceProfile{reference->text(), transcript->toPlainText()}; };
    const auto drafts = std::make_shared<QMap<QString, studio::VoiceProfile>>();
    const auto installedSamples = std::make_shared<QSet<QString>>();
    const auto mayGenerate = [=] { return installedSamples->contains(code()) || voicePermission->isChecked(); };
    const auto tried = std::make_shared<QSet<QString>>();
    const auto missing = std::make_shared<int>();
    const auto work = std::make_shared<bool>(false);
    const auto resolving = std::make_shared<bool>(false);
    const auto installing = std::make_shared<bool>(false);
    const auto stopInstall = std::make_shared<std::atomic_bool>(false);
    const auto update = [=] {
        const bool active = !*work && !*resolving, hasReference = draft().ready();
        const bool hasPython = QFileInfo(python->text()).isExecutable();
        const bool ready = active && hasPython && hasReference && mayGenerate();
        const bool managed = !studio::managedOmniVoicePython().isEmpty();
        const bool offerInstall = studio::canInstallOmniVoice();
        install->setText(managed ? V("Skonfiguruj ponownie OmniVoice…")
                                 : V("Zainstaluj OmniVoice") + QStringLiteral("…"));
        install->setVisible(offerInstall);
        install->setEnabled(active);
        setup->setVisible(offerInstall && !managed);
        for (auto *widget : QList<QWidget *>{language, choosePython, fromGame, fromFile, transcript, speech})
            widget->setEnabled(active);
        voicePermission->setVisible(hasReference && !installedSamples->contains(code()));
        voicePermission->setEnabled(active);
        profileSave->setEnabled(active && hasReference);
        const bool hasText = !speech->toPlainText().trimmed().isEmpty();
        listen->setEnabled(ready && hasText);
        generate->setEnabled(ready && hasText && bool(studio.omniVoiceQuestion(code())));
        batch->setEnabled(ready && *missing > 0);
        batch->setText(V("Uzupełnij brakującego lektora (%1)").arg(*missing));
        cancel->setVisible(*work);
        close->setVisible(!*work);
    };
    connect(python, &QLineEdit::textChanged, dialog, update);
    const auto startInstall = [=](const QString &device) {
        *work = *installing = true;
        stopInstall->store(false);
        const auto step = std::make_shared<std::atomic_int>(0);
        const auto updateProgress = [=] {
            if (stopInstall->load())
                return;
            const auto current = step->load();
            progress->setValue(current);
            switch (current) {
            case 0: status->setText(V("Przygotowywanie środowiska OmniVoice…")); break;
            case 1: status->setText(V("Instalowanie pakietów OmniVoice…")); break;
            case 2: status->setText(V("Pobieranie i sprawdzanie modelu OmniVoice…")); break;
            }
        };
        progress->setRange(0, 3);
        progress->setTextVisible(false);
        progress->show();
        status->setToolTip({});
        updateProgress();
        update();
        auto *timer = new QTimer(dialog);
        connect(timer, &QTimer::timeout, dialog, updateProgress);
        timer->start(250);
        auto *watcher = new QFutureWatcher<studio::SpeechResult>(dialog);
        connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            timer->stop();
            timer->deleteLater();
            const auto result = watcher->result();
            watcher->deleteLater();
            *work = *installing = false;
            progress->hide();
            progress->setTextVisible(true);
            if (result.ok() && !result.path.isEmpty()) {
                studio::setOmniVoicePython({});
                python->setText(result.path);
                const auto backend = studio::managedOmniVoiceBackend();
                status->setText(V("OmniVoice jest gotowy (%1).").arg(backend == "rocm" ? "ROCm" : backend.toUpper()));
            } else if (stopInstall->load()) {
                status->setText(V("Anulowano instalację OmniVoice."));
            } else {
                const auto message = V("Nie udało się zainstalować OmniVoice. Możesz spróbować ponownie.");
                status->setText(message);
                auto *failure = new QMessageBox(QMessageBox::Warning, dialog->windowTitle(), message,
                                                QMessageBox::Ok, dialog);
                failure->setTextFormat(Qt::PlainText);
                failure->setDetailedText(result.error);
                failure->setAttribute(Qt::WA_DeleteOnClose);
                failure->open();
            }
            update();
        });
        watcher->setFuture(QtConcurrent::run([stopInstall, step, device] {
            return studio::installOmniVoice(device, *stopInstall, [step](int stage) { step->store(stage); });
        }));
    };
    connect(install, &QPushButton::clicked, dialog, [=] {
        if (dialog->findChild<QMessageBox *>("omniVoiceInstallConfirmation"))
            return;
        auto *confirmation = new QMessageBox(QMessageBox::Information, V("Zainstaluj OmniVoice"),
            V("Instalator pobierze kilka GB danych. Potrzebujesz też kilku GB wolnego miejsca na dysku."),
            QMessageBox::NoButton, dialog);
        confirmation->setObjectName("omniVoiceInstallConfirmation");
        confirmation->setTextFormat(Qt::RichText);
        confirmation->setInformativeText(
            "<p>" + V("Studio utworzy własne środowisko Python, zainstaluje OmniVoice, PyTorch i FFmpeg oraz pobierze pliki modelu. Wystarczą zwykłe uprawnienia użytkownika. Po instalacji generowanie działa offline.").toHtmlEscaped() +
            "</p><p>" + V("W zależności od karty graficznej instalator może też pobrać pakiety CUDA lub ROCm.").toHtmlEscaped() +
            "</p><p>" + licenseText + "</p>");
        auto *cancelSetup = confirmation->addButton(T("Anuluj"), QMessageBox::RejectRole);
        auto *cpu = confirmation->addButton(voiceDeviceSize("cpu"), QMessageBox::AcceptRole);
        auto *gpu = confirmation->addButton(voiceDeviceSize("gpu"), QMessageBox::AcceptRole);
        confirmation->setDefaultButton(cancelSetup);
        confirmation->setEscapeButton(cancelSetup);
        confirmation->setAttribute(Qt::WA_DeleteOnClose);
        connect(confirmation, &QMessageBox::buttonClicked, dialog, [=](QAbstractButton *chosen) {
            if (chosen == cpu || chosen == gpu)
                startInstall(chosen == cpu ? "cpu" : "gpu");
        });
        confirmation->open();
    });
    const auto updateDraft = [=] {
        drafts->insert(code(), draft());
        update();
    };
    connect(reference, &QLineEdit::textChanged, dialog, [=] {
        voicePermission->setChecked(false);
        updateDraft();
    });
    connect(transcript, &QPlainTextEdit::textChanged, dialog, updateDraft);
    connect(voicePermission, &QCheckBox::toggled, dialog, update);
    connect(speech, &QPlainTextEdit::textChanged, dialog, update);
    connect(fromFile, &QPushButton::clicked, dialog, [=] {
        const auto path = QFileDialog::getOpenFileName(dialog, V("Wybierz nagranie…"), {},
            T("Nagranie WAV (*.wav)") + ";;" + V("Pliki audio (*.wav *.flac *.mp3 *.ogg *.m4a *.rsf *.wem *.at3)"));
        if (!path.isEmpty()) {
            installedSamples->remove(code());
            voicePermission->setChecked(false);
            reference->setText(path);
            transcript->clear();
            transcript->setFocus();
        }
    });
    const auto loadGameSample = [=](bool automatic) {
        const auto selectedLanguage = code();
        const auto question = automatic ? std::nullopt : studio.omniVoiceSourceQuestion(selectedLanguage);
        if (!automatic && !question) {
            status->setText(V("Zaimportuj pytanie z lektorem w wybranym języku."));
            return;
        }
        tried->insert(selectedLanguage);
        *resolving = true;
        status->setText(T("Odzyskaj media z gry"));
        status->setToolTip({});
        update();
        auto *watcher = new QFutureWatcher<studio::VoiceProfile>(dialog);
        connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto profile = watcher->result();
            watcher->deleteLater();
            *resolving = false;
            if (code() != selectedLanguage) {
                update();
                return;
            }
            if (profile.ready()) {
                if (automatic)
                    installedSamples->insert(selectedLanguage);
                else
                    installedSamples->remove(selectedLanguage);
                voicePermission->setChecked(false);
                reference->setText(profile.recording);
                transcript->setPlainText(profile.transcript);
                if (speech->toPlainText().trimmed().isEmpty())
                    speech->setPlainText(profile.transcript);
                status->setText(automatic
                    ? V("Wybrano próbkę z zainstalowanej gry. Sprawdź transkrypcję.")
                    : V("Sprawdź, czy transkrypcja odpowiada nagraniu."));
            } else if (!automatic) {
                status->setText(V("Nie udało się odczytać lektora z gry."));
            } else {
                status->setText(V("Brak próbki w przygotowanej grze dla tego języka."));
            }
            update();
        });
        watcher->setFuture(QtConcurrent::run([question, selectedLanguage, automatic] {
            if (automatic)
                return studio::omniVoiceInstalledProfile(selectedLanguage);
            const auto reference = studio::omniVoiceReference(*question);
            return reference.ok() ? studio::VoiceProfile{reference.path, question->text} : studio::VoiceProfile{};
        }));
    };
    connect(fromGame, &QPushButton::clicked, dialog, [=] { loadGameSample(false); });
    const auto reload = [=] {
        const auto selectedLanguage = code();
        const auto saved = drafts->value(selectedLanguage, studio::omniVoiceProfile(selectedLanguage));
        const auto question = studio.omniVoiceQuestion(selectedLanguage);
        const QSignalBlocker permissionSignals(voicePermission);
        voicePermission->setChecked(false);
        {
            const QSignalBlocker referenceSignals(reference), transcriptSignals(transcript), speechSignals(speech);
            reference->setText(saved.recording);
            transcript->setPlainText(saved.transcript);
            speech->setPlainText(question ? (question->ttsText.isEmpty() ? question->text : question->ttsText)
                                          : saved.transcript);
        }
        *missing = studio.missingNarrationCount(selectedLanguage);
        status->setText(V("Uzupełnianie dotyczy pytań z całego projektu w wybranym języku."));
        status->setToolTip({});
        update();
        if (!saved.ready() && !drafts->contains(selectedLanguage) && !tried->contains(selectedLanguage))
            loadGameSample(true);
    };
    connect(language, &QComboBox::currentIndexChanged, dialog, reload);
    const auto saveProfile = [=] {
        const auto saved = studio::saveOmniVoiceProfile(code(), draft());
        status->setToolTip({});
        status->setText(saved.ok() ? V("Zapisano profil dla tego języka.") : saved.error);
        if (saved.ok())
            reference->setText(saved.path);
        return saved.ok();
    };
    connect(profileSave, &QPushButton::clicked, dialog, saveProfile);
    const auto start = [=](StudioController::NarrationScope scope) {
        if (!mayGenerate())
            return;
        if (QFileInfo(reference->text()).suffix().compare("wav", Qt::CaseInsensitive) != 0 &&
            studio::configuredMediaFfmpeg().isEmpty() && !chooseMediaFfmpeg(dialog))
            return;
        if (!studio.startOmniVoice(code(), draft(), scope, speech->toPlainText()))
            return;
        *work = true;
        progress->setRange(0, 0);
        progress->show();
        status->setText(studio.status());
        update();
    };
    connect(listen, &QPushButton::clicked, dialog, [=] { start(StudioController::NarrationScope::Preview); });
    connect(generate, &QPushButton::clicked, dialog, [=] { start(StudioController::NarrationScope::Question); });
    connect(batch, &QPushButton::clicked, dialog, [=] { start(StudioController::NarrationScope::Missing); });
    connect(close, &QPushButton::clicked, dialog, &QDialog::reject);
    const auto cancelWork = [=] {
        if (*installing) {
            stopInstall->store(true);
            status->setText(V("Anulowanie instalacji…"));
        } else {
            studio.cancelOmniVoice();
        }
    };
    connect(cancel, &QPushButton::clicked, dialog, cancelWork);
    connect(dialog, &QDialog::finished, dialog, cancelWork);
    connect(&studio, &StudioController::omniVoiceProgress, dialog, [=](int done, int total) {
        progress->setRange(0, total);
        progress->setValue(done);
    });
    connect(&studio, &StudioController::omniVoiceFinished, dialog,
            [=](const QString &preview, int written, int total, bool cancelled, const QStringList &errors) {
        *work = false;
        progress->hide();
        *missing = studio.missingNarrationCount(code());
        update();
        status->setText(cancelled ? V("Anulowano. Zapisane nagrania: %1 z %2.").arg(written).arg(total)
                                  : V("Zapisane nagrania: %1 z %2.").arg(written).arg(total));
        if (!errors.isEmpty()) {
            auto *failure = new QMessageBox(QMessageBox::Warning, dialog->windowTitle(), errors.first(),
                                            QMessageBox::Ok, dialog);
            failure->setTextFormat(Qt::PlainText);
            failure->setDetailedText(errors.mid(1).join('\n'));
            failure->setAttribute(Qt::WA_DeleteOnClose);
            failure->open();
        } else if (!preview.isEmpty() && !cancelled) {
            auto *player = new MediaPreviewDialog(preview, V("Odsłuchaj próbkę"), false, {}, dialog);
            player->setAttribute(Qt::WA_DeleteOnClose);
            player->open();
            connect(player, &QObject::destroyed, [preview] { QFile::remove(preview); });
        } else if (!preview.isEmpty()) {
            QFile::remove(preview);
        }
    });
    reload();
    showDialog(dialog);
}

void MainWindow::openHostVoice(int initialTab) {
    if (studio.busy())
        return;
    commitEdits();
    showDialog(studio::createHostVoiceDialog(studio, this, initialTab));
}

void MainWindow::openQuestionPronounce() {
    if (studio.busy() || !current().contains("id"))
        return;
    commitEdits();
    showDialog(studio::createQuestionPronounceDialog(studio, this, [this] { openHostVoice(1); }));
}

void MainWindow::openTts() {
    commitEdits();
    const auto q = current();
    auto *dialog = new QDialog(this);
    dialog->setObjectName("ttsDialog");
    dialog->setWindowTitle(T("Lektor pytania"));
    dialog->setMinimumWidth(560);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(12);
    auto *backends = new QHBoxLayout;
    backends->addStretch();
    // Mod host-voice.
    auto *hostVoice = button(QCoreApplication::translate("HostVoice", "Głos hosta (BuzzToolkit)…"));
    hostVoice->setObjectName("ttsHostVoiceButton");
    hostVoice->setVisible(advancedStudio);
    backends->addWidget(hostVoice);
    connect(hostVoice, &QPushButton::clicked, dialog, [this, dialog] {
        dialog->accept();
        openHostVoice();
    });
    auto *omniVoice = button(QStringLiteral("OmniVoice…"));
    omniVoice->setObjectName("ttsOmniVoiceButton");
    backends->addWidget(omniVoice);
    col->addLayout(backends);
    connect(omniVoice, &QPushButton::clicked, dialog, [this, dialog] {
        dialog->accept();
        openOmniVoice();
    });
#ifdef Q_OS_WIN
    col->addWidget(label(T("Głosy zainstalowane w Windows · generowanie lokalne"), "muted"));
#else
    col->addWidget(label(T("eSpeak NG · generowanie lokalne"), "muted"));
#endif
    auto *voices = new QComboBox;
    int preferredVoice = -1;
    for (const auto &value : studio.ttsVoices()) {
        const auto v = value.toMap();
        voices->addItem(v["name"].toString(), v["id"]);
        // The first voice of the project's content language.
        if (preferredVoice < 0 &&
            v["language"].toString().section('-', 0, 0) == studio.packLanguage().section('-', 0, 0))
            preferredVoice = voices->count() - 1;
    }
    voices->setCurrentIndex(std::max(0, preferredVoice));
    col->addWidget(voices);
    if (voices->count() == 0) {
#ifdef Q_OS_WIN
        auto *missing = label(T("Nie znaleziono głosów SAPI. Dodaj głos systemowy w ustawieniach Windows."));
#else
        auto *missing = label(T("Zainstaluj pakiet espeak-ng i uruchom edytor ponownie."));
#endif
        missing->setStyleSheet("color:#ffcf63;");
        missing->setWordWrap(true);
        col->addWidget(missing);
    }
    col->addWidget(label(T("Tekst lektora — możesz zmienić zapis wymowy"), "muted"));
    auto *text = new QPlainTextEdit;
    text->setObjectName("ttsText");
    text->setPlainText(q["tts_text"].toString().isEmpty() ? q["question"].toString() : q["tts_text"].toString());
    text->setFixedHeight(150);
    col->addWidget(text);
    auto *rateRow = new QHBoxLayout;
    rateRow->addWidget(label(T("Wolniej"), "muted"));
    auto *rate = new QSlider(Qt::Horizontal);
    rate->setRange(-5, 5);
    rateRow->addWidget(rate, 1);
    rateRow->addWidget(label(T("Szybciej"), "muted"));
    col->addLayout(rateRow);
    auto *note = label(T("Nagranie zostanie zapisane jako WAV i przypisane do pytania. Zmiana treści pytania później "
                         "wymaga ponownego wygenerowania głosu."),
                       "small");
    note->setWordWrap(true);
    col->addWidget(note);
    auto *buttons = new QDialogButtonBox;
    buttons->addButton(T("Anuluj"), QDialogButtonBox::RejectRole);
    auto *generate = buttons->addButton(T("Generuj WAV…"), QDialogButtonBox::AcceptRole);
    generate->setObjectName("primary");
    auto update = [generate, voices, text] {
        generate->setEnabled(voices->count() > 0 && !text->toPlainText().trimmed().isEmpty());
    };
    update();
    connect(text, &QPlainTextEdit::textChanged, dialog, update);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, voices, text, rate] {
        const auto voice = voices->currentData().toString();
        const auto spoken = text->toPlainText();
        const int speed = rate->value();
        dialog->accept();
        auto file = QFileDialog::getSaveFileName(this, T("Zapisz wygenerowane nagranie"), {}, T("Nagranie WAV (*.wav)"));
        if (file.isEmpty())
            return;
        if (!file.endsWith(".wav", Qt::CaseInsensitive))
            file += ".wav";
        studio.generateAudio(QUrl::fromLocalFile(file), spoken, voice, speed);
    });
    col->addWidget(buttons);
    showDialog(dialog);
}

void MainWindow::openMods() {
    const auto args = QCoreApplication::arguments();
    const int runtime = args.indexOf("--mod-runtime");
    auto *dialog = modsDialog(this, runtime < 0 ? studio.buildSettings()["runtimeRoot"].toString() : args.value(runtime+1));
    visibleDialog = dialog;
    if (args.contains("--show-mods")) {
        dialog->setWindowFlag(Qt::Window, true);
        connect(dialog, &QDialog::finished, qApp, &QApplication::quit);
    }
    dialog->open();
    const auto view = args.value(args.indexOf("--mod-view")+1);
    if (view == "file")
        QTimer::singleShot(0, dialog, [dialog] {
            if (auto *b = dialog->findChild<QPushButton *>("installModFile")) b->click();
        });
    if (view == "github") {
        dialog->findChild<QComboBox *>("modRepository")->setFocus();
        dialog->findChild<QPushButton *>("checkModRelease")->click();
    }
}

QDialog *MainWindow::modsDialog(QWidget *parent, const QString &runtime) {
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    const auto &ui = modUi(i18n);
    dialog->setWindowTitle(ui.mods);
    auto confirmMod = [dialog, &ui](const QString &title, const QString &text) {
        QMessageBox box(QMessageBox::Warning, title, {}, QMessageBox::Yes | QMessageBox::No, dialog);
        box.setTextFormat(Qt::PlainText);
        box.button(QMessageBox::Yes)->setText(ui.yes);
        box.button(QMessageBox::No)->setText(ui.no);
        box.setDefaultButton(QMessageBox::No);
        box.setText(text);
        return box.exec() == QMessageBox::Yes;
    };
    dialog->resize(980, 600);
    auto *col = new QVBoxLayout(dialog);
    auto *root = pathRow(col, QString::fromUtf8(ui.runtime) + " (runtime)", "modsRuntime", [dialog](QLineEdit *edit) {
        const auto folder = QFileDialog::getExistingDirectory(dialog, dialog->windowTitle(), edit->text());
        if (!folder.isEmpty())
            edit->setText(folder);
    }, nullptr, QString::fromUtf8(ui.browse) + "…");
    root->setText(runtime);
    auto *repoRow = new QHBoxLayout;
    col->addLayout(repoRow);
    auto *repo = new QComboBox;
    repo->setObjectName("modRepository");
    repo->setEditable(true);
    auto repositories = QSettings().value("mods/repositories").toStringList();
    const QString officialRepo = studio::mods::officialRepository;
    const QString communityRepo = studio::mods::communityRepository;
    repositories.removeIf([&](const QString &entry) {
        const auto slug = studio::mods::githubRepository(entry);
        return !slug.compare(officialRepo, Qt::CaseInsensitive) || !slug.compare(communityRepo, Qt::CaseInsensitive);
    });
    repositories.prepend(communityRepo);
    repositories.prepend(officialRepo);
    const auto localized = [code = QString::fromUtf8(ui.code)](const QJsonObject &mod, const QString &key) {
        const auto labels = mod["translations"].toObject().value(code).toObject();
        return labels.value(key).toString(mod.value(key).toString());
    };
    repo->addItems(repositories);
    repo->lineEdit()->setPlaceholderText("https://github.com/owner/repository");
    repoRow->addWidget(repo, 1);
    auto *check = button("GitHub  /  " + QString::fromUtf8(ui.check));
    check->setObjectName("checkModRelease");
    auto *assets = new QComboBox;
    assets->setObjectName("catalogMods");
    assets->setMinimumWidth(220);
    repoRow->setStretchFactor(repo, 1);
    assets->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto *download = button(QString::fromUtf8(ui.download) + "…");
    download->setObjectName("downloadMod");
    download->setEnabled(false);
    repoRow->addWidget(check);
    repoRow->addWidget(assets, 1);
    repoRow->addWidget(download);
    auto *summary = label({}, "muted");
    summary->setObjectName("catalogDescription");
    summary->setWordWrap(true);
    summary->setTextFormat(Qt::PlainText);
    col->addWidget(summary);
    connect(assets, &QComboBox::currentIndexChanged, dialog, [=] {
        const auto text = localized(assets->currentData().toJsonObject(), "description");
        summary->setText(text);
        summary->setVisible(!text.isEmpty());
    });
    summary->hide();
    auto *list = new QListWidget;
    list->setObjectName("installedMods");
    list->setItemDelegate(new studio::gallery::ModDelegate(list));
    list->setSpacing(3);
    list->setStyleSheet("QListWidget::item { background:#272442; border-radius:8px; padding:10px; }"
                        "QListWidget::item:selected { background:#49387f; color:white; }");
    col->addWidget(list);
    auto *status = label({}, "muted");
    status->setWordWrap(true);
    col->addWidget(status);
    auto *actions = new QHBoxLayout;
    col->addLayout(actions);
    const auto refresh = [=] {
        list->clear();
        try {
            for (auto entry : studio::mods::list(root->text())) {
                const auto mod = entry.toObject();
                const auto id = mod["id"].toString();
                const auto version = mod["version"].toString();
                const bool enabled = mod["enabled"].toBool();
                auto heading = localized(mod, "name") + "    v" + version + "     •     " +
                    QString::fromUtf8(enabled ? ui.on : ui.off);
                if (mod.contains("blocked")) {
                    auto hint=localized(mod,"prepare");
                    heading+="     •     "+(hint.isEmpty()?mod["blocked"].toString():hint);
                }
                if (id == "buzz.classic-expansion" &&
                    !buzz_mods::versionAtLeast(version.toStdString(), studio::mods::officialVersion().toStdString()))
                    heading += "     →     " + QString::fromUtf8(ui.available) + " " +
                               studio::mods::officialVersion();
                auto description = localized(mod, "description");
                if (description == buzz_mod_ui::catalog[0].classic) description = ui.classic;
                else if (QString::fromUtf8(ui.code) == "pl" && !mod["descriptionPl"].toString().isEmpty())
                    description = mod["descriptionPl"].toString();
                if (description.isEmpty()) description = mod["description"].toString();
                if (description.isEmpty() && mod["type"] == "roundLibrary")
                    description = QString::fromUtf8(ui.rounds) + "  " + QString::number(mod["provides"].toArray().size());
                auto *item = new QListWidgetItem(heading + "\n" + id + "     " + description, list);
                item->setData(Qt::UserRole, mod);
                if (studio::gallery::missing(mod)) {
                    item->setText("⚠  "+item->text());
                    item->setForeground(QColor("#ffd166"));
                }
                auto details = mod["provides"].toVariant().toStringList();
                auto events = mod["events"].toVariant().toStringList();
                if (!mod["event"].toString().isEmpty()) events << mod["event"].toString();
                for (const auto &event : events)
                    details << QString::fromUtf8(ui.event) + "  " + event;
                for (const auto &value : mod["hooks"].toArray()) {
                    const auto hook = value.toObject();
                    details << "Buzz.hook." + hook["kind"].toString() + "  " + hook["target"].toString();
                }
                item->setToolTip(details.join("\n").toHtmlEscaped());
            }
            if (list->count()) list->setCurrentRow(0);
            status->setText(QString::fromUtf8(ui.restart) + " " + ui.hide);
        } catch (const std::exception &e) {
            status->setText(QString::fromUtf8(e.what()));
        }
    };
    connect(root, &QLineEdit::textChanged, dialog, refresh);
    auto *network = new QNetworkAccessManager(dialog);
    status->setObjectName("modsStatus");
    status->setTextFormat(Qt::PlainText);
    connect(repo, &QComboBox::currentTextChanged, dialog, [=] {
        assets->clear();
        download->setEnabled(false);
    });
    // Fetch catalog metadata and packaged mods only.
    auto fetch = [=](QUrl url, qint64 limit, std::function<void(QByteArray)> done,
                     std::function<void(int)> failed = {}) {
        QNetworkRequest request(url);
        request.setRawHeader("User-Agent", "BuzzQuestionStudio");
        request.setTransferTimeout(30000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        auto *reply = network->get(request);
        repo->setEnabled(false);
        check->setEnabled(false);
        download->setEnabled(false);
        root->setEnabled(false);
        status->setText(QString::fromUtf8(ui.downloading) + "  /  GitHub…");
        connect(reply, &QIODevice::readyRead, dialog, [=] {
            if (reply->bytesAvailable() > limit)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, dialog, [=] {
            reply->deleteLater();
            repo->setEnabled(true);
            check->setEnabled(true);
            root->setEnabled(true);
            download->setEnabled(assets->count() > 0);
            if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > limit) {
                status->setText(reply->errorString());
                if (failed)
                    failed(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt());
                return;
            }
            try {
                done(reply->readAll());
            } catch (const std::exception &e) {
                status->setText(QString::fromUtf8(e.what()));
            }
        });
    };
    connect(check, &QPushButton::clicked, dialog, [=] {
        const auto slug = studio::mods::githubRepository(repo->currentText());
        assets->clear();
        download->setEnabled(false);
        if (slug.isEmpty()) {
            status->setText(QString::fromUtf8(ui.enter) + "  /  github.com");
            return;
        }
        const auto display = [=](QJsonArray files, QString tag) {
            if (files.size() > 256) {
                status->setText(ui.limit);
                return;
            }
            auto append = [=](const QJsonObject &asset) {
                auto name = localized(asset, "name");
                if (asset.contains("version"))
                    name += "  v" + asset["version"].toString();
                assets->addItem(name, asset);
            };
            // Bound the bytes and requests spent on listing bare packages.
            // Larger downloads get the same manifest check on explicit selection.
            auto scan = [=](auto self, int index, qint64 budget, int requests) -> void {
                while (index < files.size()) {
                    auto asset = files.at(index++).toObject();
                    const auto size = asset["size"].toInteger();
                    if (size <= 0 || size > 256LL * 1024 * 1024)
                        continue;
                    if (size > budget || requests == 0 ||
                        (asset.contains("sha256") && size > 2 * 1024 * 1024)) {
                        append(asset);
                        continue;
                    }
                    const auto next = [=] { self(self, index, budget - size, requests - 1); };
                    fetch(
                        QUrl(asset["browser_download_url"].toString()), size,
                        [=](QByteArray payload) {
                            try {
                                auto checked = studio::mods::packageMetadata(asset, payload);
                                append(checked);
                                assets->setItemData(assets->count() - 1, payload, Qt::UserRole + 1);
                            } catch (const std::exception &) {
                                // One incompatible package must not hide its siblings.
                            }
                            next();
                        },
                        [=](int) { next(); });
                    return;
                }
                if (!assets->count()) {
                    status->setText(ui.noFiles);
                    return;
                }
                auto history = QSettings().value("mods/repositories").toStringList();
                history.removeAll(slug);
                history.prepend(slug);
                QSettings().setValue("mods/repositories", history.mid(0, 12));
                download->setEnabled(true);
                status->setText(QString::fromUtf8(ui.latest) + "  " + tag + "   /   " + slug);
            };
            scan(scan, 0, 32LL * 1024 * 1024, 24);
        };
        const auto api = "https://api.github.com/repos/" + slug;
        auto tree = [=] {
            fetch(QUrl(api + "/git/trees/HEAD?recursive=1"), 8 * 1024 * 1024, [=](QByteArray bytes) {
                auto data = QJsonDocument::fromJson(bytes).object();
                if (data["truncated"].toBool())
                    throw std::runtime_error(ui.limit);
                display(studio::mods::treeAssets(slug, data), "HEAD");
            });
        };
        fetch(
            QUrl(api + "/releases/latest"), 2 * 1024 * 1024,
            [=](QByteArray payload) {
                const auto release = QJsonDocument::fromJson(payload).object();
                const auto tag = release["tag_name"].toString();
                if (tag.isEmpty())
                    throw std::runtime_error(ui.invalid);
                const auto catalog = studio::mods::catalogUrl(slug, release);
                if (!catalog.isEmpty()) {
                    fetch(QUrl(catalog), 2 * 1024 * 1024, [=](QByteArray bytes) {
                        auto data = QJsonDocument::fromJson(bytes).object();
                        if (data["tag"] != tag)
                            throw std::runtime_error(ui.invalid);
                        display(studio::mods::catalogAssets(slug, data), tag);
                    });
                    return;
                }
                const auto files = studio::mods::releaseAssets(slug, release);
                if (files.isEmpty())
                    tree();
                else
                    display(files, tag);
            },
            [=](int code) {
                if (code == 404)
                    tree();
            });
    });
    connect(download, &QPushButton::clicked, dialog, [=] {
        const auto asset = assets->currentData().toJsonObject();
        const auto url = asset["browser_download_url"].toString();
        const auto target = root->text();
        constexpr qint64 limit = 256LL * 1024 * 1024;
        if (asset["size"].toInteger() <= 0 || asset["size"].toInteger() > limit) {
            status->setText(QString::fromUtf8(ui.limit) + "  256 MiB");
            return;
        }
        auto installDownload = [=](QByteArray payload) {
            const auto mod = studio::mods::packageMetadata(asset, payload);
            QTemporaryDir tmp;
            if (!tmp.isValid())
                throw std::runtime_error(ui.fileError);
            QFile file(tmp.filePath("download.buzzmod"));
            if (!file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size() || !file.flush())
                throw std::runtime_error(ui.fileError);
            file.close();
            const auto id = mod["id"].toString();
            auto version = mod["version"].toString();
            for (auto v : studio::mods::list(target)) {
                auto installed = v.toObject();
                if (installed["id"] == id && installed["language"].toString("all") == mod["language"].toString("all")) {
                    const auto previous = installed["version"].toString();
                    version = previous + "  →  " + version;
                    if (!buzz_mods::versionAtLeast(previous.toStdString(),
                                                   mod["version"].toString().toStdString()))
                        version += "  •  " + QString::fromUtf8(ui.available);
                    break;
                }
            }
            if (confirmMod("GitHub",
                           url + "\n\n" + id + "   " + version + "\n" + target + "\n\n" + ui.trust)) {
                studio::mods::install(target, file.fileName());
                refresh();
            } else
                status->clear();
        };
        const auto cached = assets->currentData(Qt::UserRole + 1).toByteArray();
        if (cached.isEmpty())
            fetch(QUrl(url), asset["size"].toInteger(), installDownload);
        else {
            try {
                installDownload(cached);
            } catch (const std::exception &e) {
                status->setText(QString::fromUtf8(e.what()));
            }
        }
    });
    QFile embedded(":/classic/manifest.json");
    const auto bundledName = embedded.open(QIODevice::ReadOnly)
        ? localized(QJsonDocument::fromJson(embedded.readAll()).object(), "name") : QString("Classic Rounds");
    auto *classic = button(bundledName + " • " + QString::fromUtf8(ui.update));
    classic->setObjectName("installClassicRounds");
    col->addWidget(classic);
    connect(classic, &QPushButton::clicked, dialog, [=] {
        try {
            studio::mods::installClassic(root->text());
            refresh();
        } catch (const std::exception &e) {
            QMessageBox::warning(dialog, "Classic Rounds", QString::fromUtf8(e.what()));
        }
    });
    auto *configure = button("Studio • " + QString::fromUtf8(ui.mods) + "…");
    configure->setObjectName("configureStudioTool");
    configure->setVisible(false);
    col->addWidget(configure);
    connect(list, &QListWidget::currentItemChanged, dialog, [=](QListWidgetItem *item) {
        auto m = item ? item->data(Qt::UserRole).toJsonObject() : QJsonObject{};
        configure->setVisible(m.contains("studio") && m["apiVersion"].toInt() >= 5);
        auto hint = localized(m, "prepare");
        bool missing = studio::gallery::missing(m);
        configure->setText(missing && !hint.isEmpty() ? "⚠  " + hint + "  •  " + localized(m, "name") + "…"
                                                      : "Studio • " + localized(m, "name") + "…");
        configure->setStyleSheet(
            missing ? "background:#49381f;color:#ffdf91;border:2px solid #ffd166;font-weight:bold" : "");
    });
    auto runModWorker = [=](QWidget *owner, QString title, QStringList args, int timeout) {
        QProcess proc;
        proc.start(QCoreApplication::applicationFilePath(), args);
        QProgressDialog wait(title, T("Anuluj"), 0, 0, owner);
        // Installing publishes a generation atomically. Do not kill it mid-commit.
        if (!timeout) wait.setCancelButton(nullptr);
        wait.setAutoClose(false);
        wait.setAutoReset(false);
        wait.setMinimumWidth(390);
        if (auto *bar = wait.findChild<QProgressBar *>())
            bar->setTextVisible(false);
        if (auto *label = wait.findChild<QLabel *>())
            label->setTextFormat(Qt::PlainText);
        proc.setReadChannel(QProcess::StandardError);
        wait.setWindowModality(Qt::WindowModal);
        wait.setMinimumDuration(250);
        // Block repeated clicks on the previous gallery while a new disc is scanned.
        if (owner != dialog) wait.show();
        QElapsedTimer clock;
        clock.start();
        while (!proc.waitForFinished(50) && proc.state() != QProcess::NotRunning) {
            while (proc.canReadLine()) {
                auto line = proc.readLine();
                if (!line.startsWith("BUZZ_PROGRESS "))
                    continue;
                auto progress = QJsonDocument::fromJson(line.mid(14)).object();
                wait.setRange(0, 100);
                wait.setLabelText(title + "  •  " + progress["label"].toString() + "  •  " +
                                  QString::number(progress["percent"].toInt()) + "%");
                wait.setValue(qBound(0, progress["percent"].toInt(), 100));
            }
            QCoreApplication::processEvents();
            if (timeout && (wait.wasCanceled() || clock.elapsed() > timeout)) {
                proc.kill();
                proc.waitForFinished();
                throw std::runtime_error("Studio tool stopped");
            }
        }
        auto reply = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
        if (!reply["ok"].toBool())
            throw std::runtime_error(reply["error"].toString("Studio tool failed").toStdString());
        return reply["tool"].toObject();
    };
    connect(configure, &QPushButton::clicked, dialog, [=] {
        if (!list->currentItem())
            return;
        auto m = list->currentItem()->data(Qt::UserRole).toJsonObject();
        auto id = m["id"].toString(), target = root->text(), title = localized(m, "name");
        QWidget *owner = dialog;
        auto invoke = [&](QStringList args, int timeout) {
            return runModWorker(owner, title, args + QStringList{"--runtime", target, "--id", id}, timeout);
        };
        try {
            auto spec = invoke({"--mods", "tool"}, 10000);
            QDialog wizard(dialog);
            wizard.setWindowTitle(title);
            auto fields = spec["sources"].toArray();
            const bool gallery = spec["preview"].toBool() && m["type"] == "assets" &&
                                 std::any_of(fields.constBegin(), fields.constEnd(),
                                             [](const auto &v) { return v.toObject()["gallery"] == "1"; });
            studio::gallery::Selection selection;
            int code;
            if (gallery) {
                auto preview = [&](QJsonObject values) {
                    owner = wizard.isVisible() ? static_cast<QWidget *>(&wizard) : dialog;
                    auto reply =
                        invoke({"--mods", "tool", "--inputs",
                                QString::fromUtf8(QJsonDocument(values).toJson(QJsonDocument::Compact))},
                               30000);
                    return reply["items"].toArray();
                };
                code = studio::gallery::choose(
                    wizard, fields, title, [&](QString key) { return localized(m, key); }, preview,
                    QString::fromUtf8(ui.install), T("Zapisz jako…"), T("Anuluj"),
                    m["rollbackAvailable"].toBool() ? T("Cofnij") : QString(), selection);
                owner = dialog;
            } else {
                wizard.resize(660, 320);
                auto *form = new QFormLayout(&wizard);
                auto *help = new QLabel(localized(m, "description"));
                help->setTextFormat(Qt::PlainText);
                help->setWordWrap(true);
                form->addRow(help);
                if (m["rollbackAvailable"].toBool()) {
                    auto *rollback = button(T("Cofnij") + " • " + title);
                    form->addRow(rollback);
                    connect(rollback, &QPushButton::clicked, &wizard, [&wizard] { wizard.done(3); });
                }
                QMap<QString, std::function<QString()>> values;
                for (auto v : spec["sources"].toArray()) {
                    auto src = v.toObject();
                    auto key = src["id"].toString(), kind = src["kind"].toString(), text = localized(m, key);
                    if (text.isEmpty())
                        text = src["label"].toString(key);
                    auto *caption = new QLabel(text);
                    caption->setTextFormat(Qt::PlainText);
                    if (kind == "choice") {
                        auto *combo = new QComboBox;
                        for (const auto &value : src["options"].toString().split('|')) {
                            auto label = localized(m, value.toLower());
                            combo->addItem(label.isEmpty() ? value : label, value);
                        }
                        combo->setCurrentIndex(qMax(0, combo->findData(src["default"].toString())));
                        values[key] = [combo] { return combo->currentData().toString(); };
                        form->addRow(caption, combo);
                    } else if (kind == "check") {
                        auto *box = new QCheckBox;
                        box->setChecked(src["default"].toString() == "1");
                        values[key] = [box] { return QString::number(box->isChecked()); };
                        form->addRow(caption, box);
                    } else {
                        auto *line = new QHBoxLayout;
                        auto *edit = new QLineEdit;
                        line->addWidget(edit);
                        if (kind != "text") {
                            auto *browse = button(QString::fromUtf8(ui.browse) + "…");
                            line->addWidget(browse);
                            connect(browse, &QPushButton::clicked, edit, [edit, text, kind] {
                                auto f = QFileDialog::getOpenFileName(
                                    edit, text, edit->text(),
                                    kind == "disc" ? "PS3 (*.iso *.ISO PARAM.SFO)" : "*");
                                if (!f.isEmpty())
                                    edit->setText(f);
                            });
                        } else
                            edit->setText(src["default"].toString());
                        values[key] = [edit] { return edit->text(); };
                        form->addRow(caption, line);
                    }
                }
                auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
                buttons->button(QDialogButtonBox::Save)->setText(T("Zapisz jako…"));
                buttons->button(QDialogButtonBox::Cancel)->setText(T("Anuluj"));
                form->addRow(buttons);
                connect(buttons, &QDialogButtonBox::accepted, &wizard, &QDialog::accept);
                connect(buttons, &QDialogButtonBox::rejected, &wizard, &QDialog::reject);
                code = wizard.exec();
                if (code == QDialog::Accepted)
                    for (auto it = values.begin(); it != values.end(); ++it)
                        selection.inputs[it.key()] = it.value()();
            }
            if (code == 3) {
                if (confirmMod(title, T("Cofnij") + "?")) {
                    studio::mods::rollbackResources(target, id);
                    refresh();
                }
                return;
            }
            if (code != QDialog::Accepted)
                return;
            const auto &inputs = selection.inputs;
            auto output = m["studio"].toObject()["output"].toString();
            const QString suffix =
                m["type"] == "studio" ? (output == "questions" ? ".buzz.json" : ".txt") : ".buzzresources";
            QTemporaryDir tmp;
            const bool direct = gallery && !selection.exportFile;
            if (direct && !tmp.isValid())
                throw std::runtime_error(ui.fileError);
            auto out =
                direct ? tmp.filePath("selection.buzzresources")
                       : QFileDialog::getSaveFileName(dialog, title, id + suffix, "Buzz (*" + suffix + ")");
            if (out.isEmpty())
                return;
            auto result = invoke({"--mods", "build-resources", "--inputs",
                                  QString::fromUtf8(QJsonDocument(inputs).toJson(QJsonDocument::Compact)),
                                  "--file", out},
                                 150000);
            if (m["type"] == "studio") {
                status->setText(out + "  " + result["report"].toString());
                if (output == "questions" && !QCoreApplication::arguments().contains("--show-mods") &&
                    confirmMod(title, T("Importuj") + "?"))
                    studio.openFile(QUrl::fromLocalFile(out), true);
                return;
            }
            if (gallery && !direct) {
                status->setText(out + "  " + result["report"].toString());
                return;
            }
            if (direct ||
                confirmMod(title, result["report"].toString() + "\n" + QString::fromUtf8(ui.install) + "?")) {
                studio::mods::install(target, out);
                refresh();
                for(int i=0;i<list->count();++i)
                    if(list->item(i)->data(Qt::UserRole).toJsonObject()["id"].toString()==id)
                        list->setCurrentRow(i);
            }
        } catch (const std::exception &e) {
            QMessageBox::warning(dialog, title, QString::fromUtf8(e.what()));
        }
    });
    auto *globeAudio = button("Globetrotter • " + QString::fromUtf8(ui.audio) + " — Mega Quiz (PS2 ISO)…");
    globeAudio->setObjectName("globetrotterAudio");
    col->addWidget(globeAudio);
    connect(globeAudio, &QPushButton::clicked, dialog, [=] {
        const auto disc = QFileDialog::getOpenFileName(dialog, "Buzz! Mega Quiz", {}, "PS2 (*.iso *.ISO)");
        if (disc.isEmpty()) return;
        const auto target = root->text();
        globeAudio->setEnabled(false);
        status->setText("Globetrotter • " + QString::fromUtf8(ui.audio) + "…");
        auto *watcher = new QFutureWatcher<QString>(dialog);
        connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto error = watcher->result();
            watcher->deleteLater();
            globeAudio->setEnabled(true);
            refresh();
            if (!error.isEmpty()) QMessageBox::warning(dialog, "Globetrotter", error);
        });
        watcher->setFuture(QtConcurrent::run([target,disc]() -> QString {
            try { studio::mods::installGlobeAudio(target, disc); }
            catch (const std::exception &e) { return QString::fromUtf8(e.what()); }
            return {};
        }));
    });
    const auto action = [=](QString text, std::function<void()> run) {
        auto *b = button(text);
        actions->addWidget(b);
        if (text == QString::fromUtf8(ui.toggle)) {
            connect(list, &QListWidget::currentItemChanged,b,[b](QListWidgetItem *item){
                b->setEnabled(item && !item->data(Qt::UserRole).toJsonObject().contains("blocked"));
            });
        }
        if (text.contains(".buzzmod")) b->setObjectName("installModFile");
        connect(b, &QPushButton::clicked, dialog, [=] {
            try {
                run();
                refresh();
            } catch (const std::exception &e) {
                QMessageBox::warning(dialog, ui.mods, QString::fromUtf8(e.what()));
            }
        });
    };
    for (bool folder : {false, true})
        action(folder ? QString::fromUtf8(ui.folder) + "…" : QString::fromUtf8(ui.install) + " .buzzmod…", [=] {
            const auto path = folder ? QFileDialog::getExistingDirectory(dialog, ui.mods)
                                     : QFileDialog::getOpenFileName(dialog, ui.mods, {}, "BuzzMod (*.buzzmod *.buzzresources)");
            if (path.isEmpty() || !confirmMod(ui.mods, ui.trust)) return;
            if (!folder && path.endsWith(".buzzresources", Qt::CaseInsensitive))
                runModWorker(dialog, QString::fromUtf8(ui.install),
                             {"--mods", "install", "--runtime", root->text(), "--file", path}, 0);
            else
                studio::mods::install(root->text(), path);
        });
    action(ui.toggle, [=] {
        if (auto *item = list->currentItem()) {
            const auto mod = item->data(Qt::UserRole).toJsonObject();
            studio::mods::enable(root->text(), mod["id"].toString(), !mod["enabled"].toBool());
        }
    });
    action(ui.remove, [=] {
        if (auto *item = list->currentItem()) {
            const auto id = item->data(Qt::UserRole).toJsonObject()["id"].toString();
            if (confirmMod(ui.mods, QString::fromUtf8(ui.confirm).arg(id)))
                studio::mods::uninstall(root->text(), id);
        }
    });
    action(QString::fromUtf8(ui.split) + "…", [=] {
        const auto path = QFileDialog::getOpenFileName(dialog, "Studio", {}, "EDAT (*.edat)");
        if (path.isEmpty()) return;
        const auto out = QFileDialog::getExistingDirectory(dialog, ui.emptyFolder);
        if (out.isEmpty()) return;
        if (!QDir(out).isEmpty()) throw std::runtime_error(ui.emptyFolder);
        const auto result = studio::mods::split(path, out, {});
        QMessageBox::information(dialog, ui.mods, result + "\n" + out + "/mods");
    });
    refresh();
    return dialog;
}

void MainWindow::openBuild() {
    if (advancedStudio)
        openExportDialog();
    else
        editRounds(true);
}

void MainWindow::openExportDialog() {
    commitEdits();
    if (studio.busy() || studio.languageCount() == 0)
        return;
    const auto reviewOptions = std::exchange(reviewBuildOptions, {});
    const bool wasReviewing = !reviewQuestionIds.isEmpty();
    clearBuildReview();
    if (wasReviewing)
        refreshSelection();
    const auto values = reviewOptions.isEmpty() ? studio.buildSettings() : reviewOptions;
    auto *dialog = new QDialog(this);
    dialog->setObjectName("buildPackDialog");
    dialog->setWindowTitle(P("Zbuduj paczkę quizów"));
    dialog->setMinimumWidth(680);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(10);
    auto *summary = label(P("Język pytań: %1 · %2 pytań w projekcie").arg(studio.packLanguage()).arg(studio.totalCount()),
                          "accent");
    col->addWidget(summary);
    auto *checks = new QHBoxLayout;
    auto *readiness = label(P("Sprawdzanie pytań…"), "buildReadiness");
    readiness->setWordWrap(true);
    checks->addWidget(readiness);
    auto *review = button({});
    review->setObjectName("reviewBuildIssues");
    review->hide();
    checks->addWidget(review);
    auto *missing = label({}, "muted");
    missing->setWordWrap(true);
    missing->hide();
    checks->addWidget(missing);
    checks->addStretch();
    col->addLayout(checks);
    auto *info = label(P("To wstępna kontrola. Studio sprawdzi szablon i media podczas budowania, a pominięte pytania pokaże w raporcie."),
                       "muted");
    info->setWordWrap(true);
    col->addWidget(info);
    if (studio.hasRecoverableSourceMedia()) {
        auto *recover = button(T("Odzyskaj media z gry"));
        recover->setObjectName("buildRecoverMedia");
        col->addWidget(recover, 0, Qt::AlignLeft);
        connect(recover, &QPushButton::clicked, dialog, [this, dialog] {
            dialog->accept();
            buildAfterMediaRecovery = true;
            recoverSourceMedia();
        });
    }
    auto browseFile = [this](const QString &title, const QString &filter) {
        return [this, title, filter](QLineEdit *edit) {
            const auto file = QFileDialog::getOpenFileName(this, title, edit->text(), filter);
            if (!file.isEmpty())
                edit->setText(QDir::toNativeSeparators(file));
        };
    };
    auto browseFolder = [this](const QString &title) {
        return [this, title](QLineEdit *edit) {
            const auto folder = QFileDialog::getExistingDirectory(this, title, edit->text());
            if (!folder.isEmpty())
                edit->setText(QDir::toNativeSeparators(folder));
        };
    };
    auto *templatePath = pathRow(col, P("Wybierz szablon Quiz World PACK0100"), "buildTemplatePath",
                                 browseFile(P("Wybierz szablon Quiz World PACK0100"), "PAK / EDAT (*.PAK *.pak *.edat)"));
    auto *slotNote = label({}, "muted");
    slotNote->setWordWrap(true);
    slotNote->hide();
    col->addWidget(slotNote);
    templatePath->setPlaceholderText(QDir::toNativeSeparators("…/runtime/disc/PS3_GAME/USRDIR/PACK0100/ENGPACK0100.PAK"));
    templatePath->setText(values["templatePath"].toString());
    auto *nameRow = new QHBoxLayout;
    auto *nameLabel = label(T("Nazwa paczki"), "muted");
    auto *name = new QLineEdit(values.value("packName", studio.packTitle()).toString());
    name->setObjectName("buildPackName");
    name->setAccessibleName(nameLabel->text());
    nameLabel->setBuddy(name);
    nameRow->addWidget(nameLabel);
    nameRow->addWidget(name, 1);
    col->addLayout(nameRow);
    auto *numberRow = new QHBoxLayout;
    numberRow->addWidget(label(P("Numer paczki"), "muted"));
    auto *number = new QSpinBox;
    number->setObjectName("buildPackNumber");
    number->setRange(101, 9999);
    number->setValue(values["number"].toInt());
    numberRow->addWidget(number);
    auto *automatic = new QCheckBox(P("Automatycznie"));
    automatic->setObjectName("automaticPackNumber");
    automatic->setChecked(values["automaticNumber"].toBool());
    numberRow->addWidget(automatic);
    numberRow->addStretch();
    numberRow->addWidget(label(P("Wersja gry"), "muted"));
    auto *title = new QComboBox;
    title->setObjectName("buildTitleId");
    title->addItems(titleIds);
    title->setCurrentIndex(std::max(0, int(titleIds.indexOf(values["titleId"].toString()))));
    numberRow->addWidget(title);
    col->addLayout(numberRow);
    auto *numberNote = label({}, "muted");
    numberNote->setWordWrap(true);
    col->addWidget(numberNote);

    auto *destinations = new QHBoxLayout;
    auto *saveCopy = new QCheckBox(P("Zapisz kopię .edat"));
    saveCopy->setObjectName("buildSaveCopy");
    saveCopy->setChecked(values.value("saveCopy", true).toBool());
    auto *installInGame = new QCheckBox(P("Zainstaluj w grze"));
    installInGame->setObjectName("buildInstallInGame");
    installInGame->setChecked(values["install"].toBool());
    destinations->addWidget(saveCopy);
    destinations->addWidget(installInGame);
    auto *savePkg = new QCheckBox(T("Zapisz PKG (RPCS3/PS3)"));
    savePkg->setObjectName("buildSavePkg");
    auto *outputGate = new QCheckBox(dialog);
    auto *runtimeGate = installInGame;
    {
        savePkg->setChecked(values.value("savePkg").toBool());
        destinations->addWidget(savePkg);

        outputGate->hide();

        const auto follow = [=] {
            outputGate->setChecked(saveCopy->isChecked() || savePkg->isChecked());

        };
        for (auto *box : {saveCopy, installInGame, savePkg})
            connect(box, &QCheckBox::toggled, dialog, follow);
        follow();
    }
    destinations->addStretch();
    col->addLayout(destinations);
    auto *nativePkg = new QCheckBox("PKG · " + T("Konwertuj bez modów"));
    nativePkg->setObjectName("buildNativePkg");
    nativePkg->setChecked(values.value("nativePkg", true).toBool());
    col->addWidget(nativePkg);
    auto *pkgNote = label({}, "muted");
    pkgNote->setWordWrap(true);
    pkgNote->setObjectName("buildNativePkgNote");
    col->addWidget(pkgNote);

    auto *output = pathRow(col, P("Katalog zapisanych paczek"), "buildOutputPath",
                           browseFolder(P("Wybierz katalog gotowych paczek")), outputGate);
    output->setText(values["outputDirectory"].toString());
    auto *runtime = pathRow(col, P("Środowisko gry (runtime)"), "buildRuntimePath",
                            browseFolder(P("Wybierz środowisko gry (runtime)")), runtimeGate);
    runtime->setPlaceholderText(QDir::toNativeSeparators("…/game/runtime"));
    runtime->setText(values["runtimeRoot"].toString());
    auto *installWarning = label({}, "buildInstallWarning");
    installWarning->setWordWrap(true);
    col->addWidget(installWarning);
    const auto languageSlot = std::make_shared<QString>();
    const auto refreshInstallWarning = [=] {
        if (installInGame->isChecked())
            updateInstallWarning(installWarning, runtime->text(), title->currentText(),
                                 studio::packFileName(*languageSlot, number->value()));
        else
            installWarning->hide();
    };
    const auto refreshPackSlot = [=] {
        const auto content = studio.packLanguage();
        *languageSlot = studio::templateLanguageSlot(studio::localPath(templatePath->text()), content);
        const auto gameLanguage = studio::languageCode(*languageSlot);
        const bool differentLanguage = !gameLanguage.isEmpty() && gameLanguage != content;
        if (differentLanguage)
            slotNote->setText(P("Aby zagrać, wybierz w Quiz World język %1. Język pytań i nagrań: %2.")
                                  .arg(studio::languageName(gameLanguage), studio::languageName(content)));
        slotNote->setVisible(differentLanguage);
        refreshInstallWarning();
    };
    connect(templatePath, &QLineEdit::textChanged, dialog, refreshPackSlot);
    connect(number, &QSpinBox::valueChanged, dialog, refreshInstallWarning);
    connect(runtime, &QLineEdit::textChanged, dialog, refreshInstallWarning);
    connect(title, &QComboBox::currentTextChanged, dialog, refreshInstallWarning);
    refreshPackSlot();
    auto *advanced = new QCheckBox(P("Ustawienia zaawansowane"));
    advanced->setObjectName("buildAdvanced");
    col->addWidget(advanced);
    auto *advancedBox = new QWidget;
    auto *advancedCol = new QVBoxLayout(advancedBox);
    advancedCol->setContentsMargins(0, 0, 0, 0);
    auto *baseRow = new QHBoxLayout;
    baseRow->addWidget(label(P("Baza kategorii"), "muted"));
    auto *base = new QSpinBox;
    base->setObjectName("buildCategoryBase");
    base->setRange(500, 999);
    base->setValue(values["categoryBase"].toInt());
    baseRow->addWidget(base);
    baseRow->addWidget(label(P("Instalator sprawdzi kolizje."), "small"));
    baseRow->addStretch();
    advancedCol->addLayout(baseRow);
    auto *ffmpeg = pathRow(advancedCol, P("Silnik mediów (FFmpeg)"), "buildFfmpeg",
                           browseFile(P("Wybierz FFmpeg"), {}));
    ffmpeg->setText(values["ffmpeg"].toString());
    const auto needs = studio.mediaNeeds(studio.packLanguage());
    const auto modes = needs["rounds"].toStringList();
    const int candidates = needs["warpCandidates"].toInt();
    auto *warp = new QCheckBox(T("Dodaj też pytania muzyczne do rundy „%1” (%2)")
                                   .arg(studio::pack::classicTitle("TuneWarp", i18n.language())).arg(candidates));
    warp->setObjectName("buildAddTuneWarp");
    warp->setVisible(candidates > 0);
    warp->setChecked(candidates > 0 && reviewOptions.value("addTuneWarp").toBool());
    col->insertWidget(col->indexOf(advanced), warp);
    const auto lang = studio.packLanguage();
    const bool hasTv = modes.contains("AllThatApply") || modes.contains("PointStealer");
    const bool hasClassic = std::any_of(modes.cbegin(), modes.cend(), [](const QString &type) {
        return type != "AllThatApply" && type != "PointStealer";
    });
    auto *mediaToggle = new QCheckBox(T("Głosy i multimedia · %1 rund · %2 pytań bez nagrania")
                                        .arg(modes.size()).arg(needs["missing"].toInt()));
    mediaToggle->setObjectName("buildMediaSetup");
    col->insertWidget(col->indexOf(advanced), mediaToggle);
    auto *mediaScroll = new QScrollArea;
    mediaScroll->setWidgetResizable(true);
    mediaScroll->setFrameShape(QFrame::NoFrame);
    mediaScroll->setMaximumHeight(220);
    auto *mediaBox = new QWidget;
    auto *mediaCol = new QVBoxLayout(mediaBox);
    mediaCol->setContentsMargins(0, 0, 10, 0);
    mediaScroll->setWidget(mediaBox);
    mediaScroll->hide();
    col->insertWidget(col->indexOf(advanced), mediaScroll);
    connect(mediaToggle, &QCheckBox::toggled, dialog, [=](bool on) {
        if (on) advanced->setChecked(false);
        mediaScroll->setVisible(on);
        dialog->adjustSize();
    });
    connect(advanced, &QCheckBox::toggled, dialog, [=](bool on) {
        if (on) mediaToggle->setChecked(false);
    });
    auto *state = label({}, "muted");
    state->setWordWrap(true);
    state->setObjectName("roundMediaStatus");
    mediaCol->addWidget(state);
    auto *voice = new QComboBox;
    voice->setObjectName("roundNarration");
    voice->addItem(T("Wbudowane zapowiedzi rund"), QString());
    voice->addItem(T("OmniVoice · zapowiedzi w języku pytań") + " (" + lang + ")", "omnivoice");
    const auto voiceKey = "build/introVoice/" + lang;
    if (!modes.isEmpty())
        voice->setCurrentIndex(std::max(0, voice->findData(values.value("introVoice", QSettings().value(voiceKey)))));
    voice->setEnabled(!modes.isEmpty());
    auto *speechRow = new QHBoxLayout;
    speechRow->addWidget(voice, 1);
    auto *editLines = button(T("Teksty zapowiedzi…"));
    editLines->setObjectName("hostScripts");
    editLines->setEnabled(!modes.isEmpty());
    speechRow->addWidget(editLines);
    mediaCol->addLayout(speechRow);
    auto *questions = new QCheckBox(T("OmniVoice · wygeneruj tylko brakujące nagrania pytań"));
    questions->setObjectName("narrateMissing");
    questions->setEnabled(needs["missing"].toInt() > 0);
    questions->setChecked(questions->isEnabled() && values["narrateMissing"].toBool());
    mediaCol->addWidget(questions);
    const auto currentPython = studio::omniVoicePython();
    const auto managed = studio::managedOmniVoicePython();
    const auto backend = studio::managedOmniVoiceBackend();
    const QString activeDevice = managed.isEmpty() || managed != currentPython || backend.isEmpty()
                                 ? QString() : backend == "cpu" ? "cpu" : "gpu";
    const auto deviceName = [](const QString &id) {
        return id == "gpu" ? QStringLiteral("GPU · NVIDIA CUDA / AMD ROCm") : QStringLiteral("CPU");
    };
    auto *deviceButton = button({}, "quiet");
    deviceButton->setObjectName("omniVoiceDevice");
    deviceButton->setVisible(studio::canInstallOmniVoice() && (currentPython.isEmpty() || currentPython == managed));
    mediaCol->addWidget(deviceButton, 0, Qt::AlignLeft);
    const auto showDevice = [=](const QString &id) {
        deviceButton->setText("OmniVoice · " + (id.isEmpty() ? QString("CPU / GPU") : deviceName(id)) + "…");
        deviceButton->setProperty("device", id);
    };
    showDevice(values.value("voiceDevice", activeDevice).toString());
    const auto chooseDevice = [=] {
        QDialog chooser(dialog);
        chooser.setObjectName("omniVoiceSetup");
        chooser.setWindowTitle("OmniVoice · CPU / GPU");
        chooser.setFixedWidth(530);
        auto *layout = new QVBoxLayout(&chooser);
        auto *description = label(T("Studio zainstaluje Pythona i biblioteki. Wspólny model zajmuje %1 GB.").arg(QLocale().toString(3.27, 'f', 2)));
        description->setWordWrap(true);
        layout->addWidget(description);
        layout->addWidget(label(voiceDeviceSize("cpu") + "    ·    " + voiceDeviceSize("gpu") + " (NVIDIA CUDA)"));
        auto *terms = label(voiceLicenseText(), "muted");
        terms->setWordWrap(true);
        terms->setOpenExternalLinks(true);
        layout->addWidget(terms);
        auto *devices = new QComboBox;
        devices->setObjectName("voiceDeviceChoice");
        for (const QString &id : {QString("cpu"), QString("gpu")}) {
            const auto size = QLocale().toString(id == "cpu" ? 7.3 : 11.5, 'f', 1);
            devices->addItem(deviceName(id) + "   ≈ " + size + " GB" + (activeDevice == id ? "   ✓" : ""), id);
        }
        devices->setCurrentIndex(std::max(0, devices->findData(deviceButton->property("device"))));
        layout->addWidget(devices);
        auto *note = label(T("Szacunki dla Windows. Instalacja wymaga dodatkowego miejsca tymczasowego."), "muted");
        note->setWordWrap(true);
        layout->addWidget(note);
        const QStorageInfo disk(QDir::homePath());
        if (disk.isValid() && disk.isReady())
            layout->addWidget(label(T("Wolne miejsce na %1 · %2 GB").arg(disk.rootPath(),
                QLocale().toString(disk.bytesAvailable() / 1e9, 'f', 1)), "muted"));
        auto *actions = new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto *use = actions->addButton(T("Użyj przy generowaniu"), QDialogButtonBox::AcceptRole);
        use->setObjectName("acceptVoiceDevice");
        connect(actions, &QDialogButtonBox::accepted, &chooser, &QDialog::accept);
        connect(actions, &QDialogButtonBox::rejected, &chooser, &QDialog::reject);
        layout->addWidget(actions);
        if (chooser.exec() != QDialog::Accepted) return false;
        showDevice(devices->currentData().toString());
        return true;
    };
    connect(deviceButton, &QPushButton::clicked, dialog, chooseDevice);
    auto *profile = button(T("Dodaj próbkę głosu dla języka %1…").arg(lang), "quiet");
    profile->setObjectName("hostVoiceProfile");
    mediaCol->addWidget(profile, 0, Qt::AlignLeft);
    auto *splitMods = new QCheckBox(T("Korzystaj z opcjonalnych modów audio i wideo"));
    splitMods->setChecked(values.value("splitMods", true).toBool());
    auto *modActions = new QHBoxLayout;
    modActions->addWidget(splitMods, 1);
    auto *manageMods = button(QString::fromUtf8(modUi(i18n).mods) + "…");
    manageMods->setObjectName("mediaMods");
    modActions->addWidget(manageMods);
    mediaCol->addLayout(modActions);
    auto *roundMedia = new QCheckBox(P("Skopiuj filmy i muzykę rund z Quiz TV (tylko do użytku lokalnego)"));
    roundMedia->setObjectName("buildQuizTvRoundMedia");
    roundMedia->setChecked(values["quizTvRoundMedia"].toBool());
    mediaCol->addWidget(roundMedia);
    auto *tvBox = new QWidget;
    auto *tvLayout = new QVBoxLayout(tvBox);
    tvLayout->setContentsMargins(0, 0, 0, 0);
    mediaCol->addWidget(tvBox);
    tvBox->setVisible(hasTv);
    auto *quizTv = pathRow(tvLayout, "Buzz! Quiz TV (ISO / GLOBALSCRIPTS.PAK)", "buildQuizTvSource",
                           browseFile("Buzz! Quiz TV", "Quiz TV (*.iso *.ISO GLOBALSCRIPTS.PAK globalscripts.pak)"));
    quizTv->setText(reviewOptions.isEmpty() && !needs["tv"].toString().isEmpty()
                    ? needs["tv"].toString() : values["quizTvSource"].toString());
    auto *legacyMedia = new QCheckBox(T("Eksportuj oryginalne multimedia klasycznych rund jako opcjonalny mod"));
    legacyMedia->setObjectName("buildClassicMedia");
    legacyMedia->setChecked(values["classicMedia"].toBool());
    mediaCol->addWidget(legacyMedia);
    auto *classicBox = new QWidget;
    auto *classicLayout = new QVBoxLayout(classicBox);
    classicLayout->setContentsMargins(0, 0, 0, 0);
    mediaCol->addWidget(classicBox);
    classicBox->setVisible(hasClassic);
    auto *classicPath = pathRow(classicLayout, T("Brakujące źródło klasycznych rund (ISO)"), "buildClassicSource",
                                browseFile("Buzz!", "ISO (*.iso *.ISO)"));
    classicPath->setText(values.value("classicSource", needs["classic"]).toString());
    roundMedia->setVisible(hasTv);
    legacyMedia->setVisible(hasClassic);
    const auto refreshMedia = [=] {
        QStringList status;
        if (!modes.isEmpty()) status << T("Dyski i muzyka Quiz World są wbudowane.");
        const auto modStatus = [&](const QString &id) {
            if (runtime->text().isEmpty()) return T("wybierz runtime");
            const auto base = QDir(runtime->text()).filePath("mods/" + id);
            if (!QFileInfo(base + "." + lang + ".buzzmod").isFile() && !QFileInfo(base + ".all.buzzmod").isFile())
                return T("brak dodatku");
            return QFileInfo::exists(base + "/disabled") ? T("wyłączony") : T("zainstalowany");
        };
        if (hasTv) status << "Quiz TV · " + modStatus("buzz.quiz-tv.media");
        if (hasClassic) status << T("Klasyczne rundy · ") + modStatus("buzz.classic-rounds.media");
        status << (studio::omniVoicePython().isEmpty() ? T("OmniVoice wymaga instalacji.") : T("OmniVoice gotowy."));
        status << (studio::omniVoiceProfile(lang).ready() ? T("Zapisano próbkę głosu.")
                   : T("Studio poszuka głosu w PACK0100 dla języka %1.").arg(lang));
        state->setText(status.join("  "));
    };
    connect(runtime, &QLineEdit::textChanged, dialog, refreshMedia);
    refreshMedia();
    connect(manageMods, &QPushButton::clicked, dialog, [=] {
        auto *manager = modsDialog(dialog, runtime->text());
        connect(manager, &QDialog::finished, dialog, [=] {
            runtime->setText(manager->findChild<QLineEdit *>("modsRuntime")->text());
            refreshMedia();
        });
        manager->open();
    });
    connect(profile, &QPushButton::clicked, dialog, [=] {
        const auto path = QFileDialog::getOpenFileName(dialog, T("Próbka głosu"), {}, "Audio (*.wav *.mp3 *.flac *.rsf *.ogg)");
        if (path.isEmpty()) return;
        const auto text = QInputDialog::getMultiLineText(dialog, lang, T("Dokładny tekst nagrania"));
        if (text.trimmed().isEmpty()) return;
        const auto result = studio::saveOmniVoiceProfile(lang, {path, text});
        if (!result.ok()) QMessageBox::warning(dialog, "OmniVoice", result.error);
        refreshMedia();
    });
    const auto lineKey = "build/hostLines/" + lang;
    dialog->setProperty("hostLines", values.value("hostLines", QSettings().value(lineKey)));
    connect(editLines, &QPushButton::clicked, dialog, [=] {
        QDialog editor(dialog);
        editor.setWindowTitle(T("Teksty prowadzącego · %1").arg(lang));
        editor.setMinimumWidth(580);
        auto *form = new QFormLayout(&editor);
        auto lines = dialog->property("hostLines").toMap();
        QMap<QString, QLineEdit *> fields;
        for (const auto &mode : modes) {
            auto *field = new QLineEdit(lines.value(mode, studio::pack::hostIntroduction(mode, lang)).toString());
            field->setObjectName("hostLine" + mode);
            fields.insert(mode, field);
            form->addRow(studio::pack::classicTitle(mode, lang), field);
        }
        auto *reset = button(T("Wygeneruj teksty od nowa"));
        form->addRow(reset);
        connect(reset, &QPushButton::clicked, &editor, [=] {
            for (const auto &mode : modes) fields[mode]->setText(studio::pack::hostIntroduction(mode, lang));
        });
        auto *actions = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        form->addRow(actions);
        connect(actions, &QDialogButtonBox::accepted, &editor, &QDialog::accept);
        connect(actions, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
        if (!editor.exec()) return;
        for (const auto &mode : modes) {
            const auto line = fields[mode]->text().trimmed();
            if (line.isEmpty() || line == studio::pack::hostIntroduction(mode, lang)) lines.remove(mode);
            else lines[mode] = line;
        }
        dialog->setProperty("hostLines", lines);
        QSettings().setValue(lineKey, lines);
        voice->setCurrentIndex(1);
    });
    const auto nativeOnly = [=] {
        return savePkg->isChecked() && nativePkg->isChecked() &&
               !saveCopy->isChecked() && !installInGame->isChecked();
    };
    const auto updateVoice = [=] {
        const bool original = !nativeOnly() && !voice->currentIndex();
        voice->setEnabled(!nativeOnly() && !modes.isEmpty());
        editLines->setEnabled(voice->isEnabled());
        for (auto *widget : {roundMedia, legacyMedia, splitMods}) widget->setEnabled(original);
        tvBox->setEnabled(original);
        classicBox->setEnabled(original);
        manageMods->setEnabled(original);
    };
    connect(voice, &QComboBox::currentIndexChanged, dialog, updateVoice);
    updateVoice();
    auto *addons = new QLineEdit(values["addons"].toString());
    addons->setPlaceholderText(modUi(i18n).addonIds);
    auto *addonRow = new QHBoxLayout;
    addonRow->addWidget(addons);
    auto *chooseMod = button(QString::fromUtf8(modUi(i18n).mods) + "…");
    addonRow->addWidget(chooseMod);
    advancedCol->addLayout(addonRow);
    connect(chooseMod, &QPushButton::clicked, dialog, [=] {
        try {
            QStringList choices;
            for (const auto &row : studio::mods::list(runtime->text())) {
                const auto mod = row.toObject();
                const auto id = mod["id"].toString();
                const auto lang = mod["language"].toString("all");
                if (!mod["enabled"].toBool() || mod["rounds"].toArray().isEmpty() ||
                    (lang != "all" && lang != studio.packLanguage()) ||
                    id == "buzz.quiz-tv" || id == "buzz.classic-rounds")
                    continue; // Built-ins follow the questions automatically.
                choices << id + "  ·  " + mod["name"].toString();
            }
            if (choices.isEmpty()) {
                QMessageBox::information(dialog, modUi(i18n).mods, modUi(i18n).unavailable);
                return;
            }
            const auto selected = QInputDialog::getItem(dialog, modUi(i18n).mods, modUi(i18n).addRound, choices, 0, false);
            const auto id = selected.section("  ·  ", 0, 0);
            auto ids = addons->text().split(',', Qt::SkipEmptyParts);
            if (!id.isEmpty() && !ids.contains(id)) {
                ids << id;
                addons->setText(ids.join(','));
            }
        } catch (const std::exception &e) {
            QMessageBox::warning(dialog, modUi(i18n).mods, QString::fromUtf8(e.what()));
        }
    });
    auto *advancedScroll = new QScrollArea;
    advancedScroll->setWidgetResizable(true);
    advancedScroll->setFrameShape(QFrame::NoFrame);
    advancedScroll->setWidget(advancedBox);
    advancedScroll->setMaximumHeight(165);
    advancedScroll->hide();
    connect(advanced, &QCheckBox::toggled, dialog, [dialog, advancedScroll](bool on) {
        advancedScroll->setVisible(on);
        dialog->adjustSize();
    });
    col->addWidget(advancedScroll);
    connect(number, &QSpinBox::valueChanged, base, [automatic, base](int value) {
        if (!automatic->isChecked() && value >= 101 && value <= 105)
            base->setValue(500 + (value - 101) * 100);
    });
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *cancel = button(P("Anuluj"), "quiet");
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    auto *build = button(P("Zbuduj"), "primary");
    build->setObjectName("startPackBuild");
    build->setProperty("primary", true);
    for (auto *b : {cancel, build})
        buttons->addWidget(b);
    build->setDefault(true);
    col->addLayout(buttons);
    auto validate = [=] {
        const bool pkg = savePkg && savePkg->isChecked();
        const bool saving = saveCopy->isChecked() || pkg;
        const bool installing = installInGame->isChecked();
        const bool ready = number->value() >= 101 && !name->text().trimmed().isEmpty() &&
                           !templatePath->text().trimmed().isEmpty() &&
                           studio.totalCount() > 0 && (saving || installing) &&
                           (!saving || !output->text().trimmed().isEmpty()) &&
                           (!installing || !runtime->text().trimmed().isEmpty());
        build->setEnabled(ready);
    };
    validate();
    for (auto *edit : {name, templatePath, output, runtime})
        connect(edit, &QLineEdit::textChanged, dialog, validate);
    const auto refreshAutomaticNumber = [=] {
        if (!automatic->isChecked())
            return;
        const auto outputDirectory = (saveCopy->isChecked() || savePkg->isChecked()) ? studio::localPath(output->text()) : QString();
        const int chosen = studio::nextAvailablePackNumber(outputDirectory,
            studio::localPath(runtime->text()), title->currentText(), *languageSlot);
        number->setValue(chosen ? chosen : 100);
        numberNote->setText(chosen ? P("Studio wybiera pierwszy wolny numer paczki.")
                                  : P("Brak wolnego numeru paczki w wybranych folderach."));
        validate();
    };
    const auto updateNumberMode = [=] {
        const bool useAutomatic = automatic->isChecked();
        const bool wasAutomatic = !number->isEnabled();
        number->setEnabled(!useAutomatic);
        number->setMinimum(useAutomatic ? 100 : 101);
        number->setSpecialValueText(useAutomatic ? QStringLiteral("—") : QString());
        base->setEnabled(!useAutomatic);
        base->setMinimum(useAutomatic ? 499 : 500);
        base->setSpecialValueText(useAutomatic ? P("Automatycznie") : QString());
        if (useAutomatic) {
            base->setValue(499);
            refreshAutomaticNumber();
        } else {
            if (wasAutomatic)
                base->setValue(number->value() <= 105 ? 500 + (number->value() - 101) * 100
                                                      : values["categoryBase"].toInt());
            numberNote->setText(P("Wybierz inny numer dla każdej paczki, którą chcesz mieć w grze w tym samym języku."));
            validate();
        }
    };
    connect(number, &QSpinBox::valueChanged, dialog, validate);
    connect(automatic, &QCheckBox::toggled, dialog, updateNumberMode);
    for (auto *edit : {templatePath, output, runtime})
        connect(edit, &QLineEdit::textChanged, dialog, refreshAutomaticNumber);
    connect(title, &QComboBox::currentTextChanged, dialog, refreshAutomaticNumber);
    const auto updatePkg = [=] {
        nativePkg->setVisible(savePkg->isChecked());
        warp->setEnabled(candidates > 0 && !nativeOnly());
        pkgNote->setVisible(savePkg->isChecked() && (!modes.isEmpty() || warp->isChecked() || !addons->text().trimmed().isEmpty()));
        pkgNote->setText(nativePkg->isChecked()
            ? T("Tylko PKG zostanie przekonwertowany. Projekt, EDAT i instalacja w grze zachowają rundy z moda.")
            : T("PKG może wymagać modów niedostępnych na PS3 i w RPCS3."));
        addons->setEnabled(!nativeOnly());
        chooseMod->setEnabled(!nativeOnly());
        updateVoice();
    };
    const auto updateDestinations = [=] {
        updatePkg();
        refreshAutomaticNumber();
        refreshInstallWarning();
        validate();
    };
    connect(warp, &QCheckBox::toggled, dialog, updatePkg);
    connect(nativePkg, &QCheckBox::toggled, dialog, updateDestinations);
    connect(addons, &QLineEdit::textChanged, dialog, updatePkg);
    connect(saveCopy, &QCheckBox::toggled, dialog, updateDestinations);
    connect(installInGame, &QCheckBox::toggled, dialog, updateDestinations);
    if (savePkg)
        connect(savePkg, &QCheckBox::toggled, dialog, updateDestinations);
    updateNumberMode();
    updateDestinations();
    const auto readOptions = [=] {
        return QVariantMap{{"packName", name->text().trimmed()}, {"number", number->value()},
                           {"categoryBase", base->value()},
                           {"templatePath", templatePath->text()}, {"outputDirectory", output->text()},
                           {"runtimeRoot", runtime->text()},      {"titleId", title->currentText()},
                           {"addTuneWarp", warp->isEnabled() && warp->isChecked()},
                           {"splitMods", splitMods->isChecked()}, {"classicSource", classicPath->text()},
                           {"voiceDevice", deviceButton->property("device")}, {"hostLines", dialog->property("hostLines")}, {"narrateMissing", questions->isChecked()},
                           {"mediaSetup", mediaToggle->isChecked()}, {"addons", addons->text()},
                           {"quizTvSource", quizTv->text()},      {"quizTvRoundMedia", roundMedia->isEnabled() && roundMedia->isChecked()},
                           {"introVoice", voice->currentData()}, {"classicMedia", legacyMedia->isEnabled() && legacyMedia->isChecked()},
                           {"ffmpeg", ffmpeg->text()},             {"skipInvalid", true},
                           {"automaticNumber", automatic->isChecked()},
                           {"saveCopy", saveCopy->isChecked()}, {"install", installInGame->isChecked()},
                           {"savePkg", savePkg->isChecked()}, {"nativePkg", nativePkg->isChecked()}};
    };
    auto *checker = new QFutureWatcher<studio::BuildReadiness>(dialog);
    connect(checker, &QFutureWatcher<studio::BuildReadiness>::finished, dialog, [=] {
        const auto counts = checker->result();
        readiness->setText(P("Gotowe: %1").arg(counts.ready));
        review->setText(P("Do poprawy: %1").arg(counts.issues.size()));
        review->setEnabled(!counts.issues.isEmpty());
        review->show();
        missing->setText(P("Puste w tym języku: %1").arg(counts.missingLanguage));
        missing->setVisible(counts.missingLanguage > 0);
        if (!counts.issues.isEmpty()) {
            connect(review, &QPushButton::clicked, dialog, [this, dialog, advanced, readOptions, questionsToFix = counts.issues] {
                reviewBuildOptions = readOptions();
                reviewBuildOptions["advanced"] = advanced->isChecked();
                dialog->accept();
                showBuildIssues(questionsToFix);
            });
        }
        checker->deleteLater();
    });
    checker->setFuture(studio.checkBuildReadiness());
    connect(build, &QPushButton::clicked, dialog, [=] {
        refreshAutomaticNumber();
        if (!build->isEnabled())
            return;
        const bool install = installInGame->isChecked();
        const auto replace = install
            ? confirmPackReplacement(dialog, runtime->text(), title->currentText(),
                                     studio::packFileName(*languageSlot, number->value()))
            : std::optional<bool>(false);
        if (!replace.has_value())
            return;
        const bool synth = (!nativeOnly() && voice->currentIndex()) || questions->isChecked();
        if (roundMedia->isEnabled() && roundMedia->isChecked() && hasTv && !QFileInfo::exists(quizTv->text())) {
            mediaToggle->setChecked(true);
            browseFile("Quiz TV", "Quiz TV (*.iso *.ISO GLOBALSCRIPTS.PAK globalscripts.pak)")(quizTv);
            if (!QFileInfo::exists(quizTv->text())) return;
        }
        if (legacyMedia->isEnabled() && legacyMedia->isChecked() && hasClassic && !QFileInfo::exists(classicPath->text())) {
            mediaToggle->setChecked(true);
            browseFile("Buzz!", "ISO (*.iso *.ISO)")(classicPath);
            if (!QFileInfo::exists(classicPath->text())) return;
        }
        if (synth && currentPython.isEmpty()) {
            if (!studio::canInstallOmniVoice()) {
                QMessageBox::warning(dialog, "OmniVoice", T("Instalacja automatyczna wymaga Windows lub Linux x86-64."));
                return;
            }
            if (deviceButton->property("device").toString().isEmpty() && !chooseDevice()) return;
        }
        const auto device = deviceButton->property("device").toString();
        const bool setup = synth && !device.isEmpty() && device != activeDevice;
        // The managed environment includes FFmpeg.
        if (!setup && ffmpeg->text().isEmpty() && (studio.packNeedsFfmpeg() || synth ||
            (!nativeOnly() && (roundMedia->isChecked() || legacyMedia->isChecked())))) {
            if (studio::configuredMediaFfmpeg().isEmpty() && !chooseMediaFfmpeg())
                return;
            ffmpeg->setText(studio::configuredMediaFfmpeg());
        }
        auto options = readOptions();
        if (!hasTv) options["quizTvRoundMedia"] = false;
        if (!hasClassic) options["classicMedia"] = false;
        if (synth && !studio::omniVoiceProfile(lang).ready()) {
            bool available = false;
            const QStringList roots{QFileInfo(templatePath->text()).absolutePath(),
                                    QDir(runtime->text()).filePath("disc/PS3_GAME/USRDIR/PACK0100")};
            for (const auto &root : roots)
                for (const auto &file : QDir(root).entryList({"*PACK0100.PAK"}, QDir::Files))
                    available |= studio::mediaLanguageRank(lang, file.left(3)) > 0;
            if (!available && !studio::mediaLanguageRank(lang, QFileInfo(templatePath->text()).fileName().left(3))) {
                mediaToggle->setChecked(true);
                if (QMessageBox::question(dialog, "OmniVoice",
                        T("Nie znaleziono PACK0100 dla języka %1. Dodać próbkę głosu?").arg(lang)) != QMessageBox::Yes)
                    return;
                profile->click();
                if (!studio::omniVoiceProfile(lang).ready()) return;
            }
        }
        if (setup) options["installOmniVoice"] = device;
        options["replaceInstalled"] = *replace;
        dialog->accept();
        if (!modes.isEmpty()) QSettings().setValue(voiceKey, voice->currentData());
        studio.buildPack(options, install);
    });
    advanced->setChecked(values["advanced"].toBool());
    mediaToggle->setChecked(values["mediaSetup"].toBool() || (voice->currentIndex() > 0 && !advanced->isChecked()));
    showDialog(dialog);
}

void MainWindow::openInstalledPacks() {
    if (studio.busy())
        return;
    const auto values = studio.buildSettings();
    auto *dialog = new QDialog(this);
    dialog->setObjectName("installedPacksDialog");
    dialog->setWindowTitle(P("Zainstalowane paczki"));
    dialog->setMinimumSize(780, 430);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(10);
    auto *runtime = pathRow(col, P("Środowisko gry (runtime)"), "managePacksRuntime", [dialog](QLineEdit *edit) {
        const auto folder = QFileDialog::getExistingDirectory(dialog, P("Wybierz środowisko gry (runtime)"), edit->text());
        if (!folder.isEmpty())
            edit->setText(QDir::toNativeSeparators(folder));
    });
    runtime->setPlaceholderText(QDir::toNativeSeparators("…/game/runtime"));
    runtime->setText(values["runtimeRoot"].toString());
    auto *target = new QHBoxLayout;
    target->addWidget(label(P("Wersja gry"), "muted"));
    auto *title = new QComboBox;
    title->setObjectName("managePacksTitle");
    title->addItems(titleIds);
    title->setCurrentIndex(std::max(0, int(titleIds.indexOf(values["titleId"].toString()))));
    target->addWidget(title);
    target->addStretch();
    auto *refresh = button(P("Odśwież"));
    refresh->setObjectName("refreshInstalledPacks");
    target->addWidget(refresh);
    col->addLayout(target);

    constexpr int pathRole = Qt::UserRole, titleRole = Qt::UserRole + 1, errorRole = Qt::UserRole + 2,
                  verificationRole = Qt::UserRole + 3;
    auto *tree = new QTreeWidget;
    tree->setObjectName("installedPacksList");
    tree->setAccessibleName(dialog->windowTitle());
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setHeaderLabels({T("Nazwa paczki"), P("Numer paczki"), P("Język gry"), P("Wersja gry"),
                           P("Sprawdzenie numeru")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i < tree->columnCount(); ++i)
        tree->header()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
    col->addWidget(tree, 1);
    auto *verification = label({}, "installedPackVerification");
    verification->setTextFormat(Qt::PlainText);
    verification->setWordWrap(true);
    verification->hide();
    col->addWidget(verification);
    auto *status = label({}, "muted");
    status->setObjectName("installedPacksStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    col->addWidget(status);

    auto *buttons = new QHBoxLayout;
    auto *install = button(T("Zainstaluj paczkę .edat…"));
    auto *restore = button(P("Przywróć usuniętą paczkę…"));
    restore->setObjectName("restoreRemovedPack");
    auto *reveal = button(P("Pokaż folder"));
    auto *remove = button(P("Usuń paczkę"), "danger");
    remove->setObjectName("removeInstalledPack");
    auto *done = button(P("Gotowe"), "primary");
    buttons->addWidget(install);
    buttons->addWidget(restore);
    buttons->addStretch();
    for (auto *action : {reveal, remove, done})
        buttons->addWidget(action);
    col->addLayout(buttons);

    const auto updateSelection = [=] {
        const auto *item = tree->currentItem();
        reveal->setEnabled(item);
        remove->setEnabled(item && item->data(0, errorRole).toString().isEmpty());
        const auto issues = item ? item->data(0, verificationRole).toString() : QString();
        verification->setText(issues);
        verification->setVisible(!issues.isEmpty());
    };
    connect(tree, &QTreeWidget::currentItemChanged, dialog, updateSelection);
    auto *scanTimer = new QTimer(dialog);
    scanTimer->setSingleShot(true);
    scanTimer->setInterval(200);
    const auto revision = std::make_shared<int>(0);
    const auto removedBackup = std::make_shared<QString>();
    const auto scheduleScan = [=] {
        ++*revision;
        removedBackup->clear();
        tree->clear();
        updateSelection();
        restore->setEnabled(false);
        install->setEnabled(false);
        status->setText(P("Odczytywanie zainstalowanych paczek…"));
        status->setToolTip({});
        scanTimer->start();
    };
    connect(scanTimer, &QTimer::timeout, dialog, [=] {
        const auto root = studio::localPath(runtime->text());
        const auto titleId = title->currentText();
        const int version = *revision;
        auto *watcher = new QFutureWatcher<studio::InstalledPackList>(dialog);
        connect(watcher, &QFutureWatcher<studio::InstalledPackList>::finished, dialog, [=] {
            const auto result = watcher->result();
            watcher->deleteLater();
            if (version != *revision)
                return;
            for (const auto &pack : result.packs) {
                const bool validNumber = pack.verificationIssues.isEmpty();
                auto *item = new QTreeWidgetItem(tree, {pack.title, pack.number ? QString::number(pack.number) : "—",
                                                       studio::languageName(studio::languageCode(pack.language)),
                                                       pack.titleId, validNumber ? P("Zgodny") : P("Wykryto problem")});
                item->setData(0, pathRole, pack.path);
                item->setData(0, titleRole, pack.titleId);
                item->setData(0, errorRole, pack.removalError);
                const auto issues = pack.verificationIssues.join('\n');
                item->setData(0, verificationRole, issues);
                item->setToolTip(0, QDir::toNativeSeparators(pack.path).toHtmlEscaped());
                if (!validNumber) {
                    item->setForeground(4, QColor("#ffcf63"));
                    item->setToolTip(4, issues.toHtmlEscaped().replace('\n', "<br>"));
                }
            }
            if (!result.error.isEmpty())
                status->setText(result.error);
            else if (!removedBackup->isEmpty()) {
                status->setText(P("Paczka przeniesiona do kopii zapasowych."));
                status->setToolTip(QDir::toNativeSeparators(*removedBackup).toHtmlEscaped());
            } else if (result.packs.isEmpty())
                status->setText(P("Brak zainstalowanych własnych paczek."));
            else
                status->setText({});
            install->setEnabled(result.error.isEmpty());
            restore->setEnabled(result.error.isEmpty() && QDir(QDir(root).filePath("pack-backups")).exists());
        });
        watcher->setFuture(QtConcurrent::run([root, titleId] { return studio::installedPacks(root, titleId); }));
    });
    connect(runtime, &QLineEdit::textChanged, dialog, scheduleScan);
    connect(title, &QComboBox::currentTextChanged, dialog, scheduleScan);
    connect(refresh, &QPushButton::clicked, dialog, scheduleScan);
    const auto choosePack = [=](bool fromBackups) {
        const auto root = studio::localPath(runtime->text());
        auto start = values["outputDirectory"].toString();
        if (fromBackups)
            start = removedBackup->isEmpty() ? QDir(root).filePath("pack-backups") : *removedBackup;
        const auto source = QFileDialog::getOpenFileName(dialog, P("Wybierz paczkę do instalacji"), start, "EDAT (*.edat)");
        if (source.isEmpty())
            return;
        const auto titleId = title->currentText();
        dialog->accept();
        openInstall(source, root, titleId);
    };
    connect(install, &QPushButton::clicked, dialog, [choosePack] { choosePack(false); });
    connect(restore, &QPushButton::clicked, dialog, [choosePack] { choosePack(true); });
    connect(reveal, &QPushButton::clicked, dialog, [=] {
        if (const auto *item = tree->currentItem())
            studio.revealFile(QUrl::fromLocalFile(item->data(0, pathRole).toString()));
    });
    connect(remove, &QPushButton::clicked, dialog, [=] {
        const auto *item = tree->currentItem();
        if (!item)
            return;
        const auto root = studio::localPath(runtime->text());
        const auto titleId = item->data(0, titleRole).toString();
        const auto fileName = QFileInfo(item->data(0, pathRole).toString()).fileName();
        QMessageBox confirm(QMessageBox::Warning, P("Usunąć zainstalowaną paczkę?"),
                            P("Paczka %1 zostanie przeniesiona do kopii zapasowych. Uruchom grę ponownie.")
                                .arg(item->text(0)),
                            QMessageBox::NoButton, dialog);
        confirm.setObjectName("confirmRemoveInstalledPack");
        confirm.setTextFormat(Qt::PlainText);
        confirm.setInformativeText(fileName + QStringLiteral(" · ") + titleId);
        auto *cancel = confirm.addButton(P("Anuluj"), QMessageBox::RejectRole);
        auto *move = confirm.addButton(P("Usuń paczkę"), QMessageBox::DestructiveRole);
        confirm.setDefaultButton(cancel);
        confirm.exec();
        if (confirm.clickedButton() != move)
            return;
        QString error;
        const auto backup = studio::removeInstalledPack(root, titleId, fileName, &error);
        if (backup.isEmpty()) {
            status->setText(error);
            return;
        }
        scheduleScan();
        *removedBackup = backup;
    });
    connect(done, &QPushButton::clicked, dialog, &QDialog::accept);
    scheduleScan();
    showDialog(dialog);
}

void MainWindow::openInstall(const QString &source, const QString &runtimeRoot, const QString &titleId) {
    const auto installName = studio::installFileName(source);
    const auto values = studio.buildSettings();
    auto *dialog = new QDialog(this);
    dialog->setObjectName("installPackDialog");
    dialog->setWindowTitle(P("Zainstaluj paczkę"));
    dialog->setMinimumWidth(600);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(12);
    auto *file = label(QDir::toNativeSeparators(source), "accent");
    file->setWordWrap(true);
    col->addWidget(file);
    auto *runtime = pathRow(col, P("Środowisko gry (runtime)"), "installRuntime", [this](QLineEdit *edit) {
        const auto folder = QFileDialog::getExistingDirectory(this, P("Wybierz środowisko gry (runtime)"), edit->text());
        if (!folder.isEmpty())
            edit->setText(QDir::toNativeSeparators(folder));
    });
    runtime->setPlaceholderText(QDir::toNativeSeparators("…/game/runtime"));
    runtime->setText(runtimeRoot.isEmpty() ? values["runtimeRoot"].toString() : QDir::toNativeSeparators(runtimeRoot));
    auto *row = new QHBoxLayout;
    row->addWidget(label(P("Wersja gry"), "muted"));
    auto *title = new QComboBox;
    title->addItems(titleIds);
    title->setCurrentIndex(std::max(0, int(titleIds.indexOf(titleId.isEmpty() ? values["titleId"].toString() : titleId))));
    row->addWidget(title);
    row->addStretch();
    col->addLayout(row);
    auto *note = label(P("Sprawdzimy paczkę i kolizje kategorii. Jeśli zastępujesz wcześniejszą wersję, najpierw "
                         "powstanie jej kopia zapasowa. Po instalacji uruchom grę ponownie."),
                       "muted");
    note->setWordWrap(true);
    col->addWidget(note);
    auto *bundled = new QCheckBox(modUi(i18n).bundled);
    col->addWidget(bundled);
    auto *installWarning = label({}, "installWarning");
    installWarning->setWordWrap(true);
    col->addWidget(installWarning);
    const auto refreshInstallWarning = [=] {
        updateInstallWarning(installWarning, runtime->text(), title->currentText(), installName);
    };
    connect(runtime, &QLineEdit::textChanged, dialog, refreshInstallWarning);
    connect(title, &QComboBox::currentTextChanged, dialog, refreshInstallWarning);
    refreshInstallWarning();
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *cancel = button(P("Anuluj"), "quiet");
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    auto *install = button(P("Zainstaluj"), "primary");
    install->setEnabled(!runtime->text().isEmpty());
    connect(runtime, &QLineEdit::textChanged, install, [install](const QString &t) { install->setEnabled(!t.isEmpty()); });
    connect(install, &QPushButton::clicked, dialog, [=] {
        const auto replace = confirmPackReplacement(dialog, runtime->text(), title->currentText(),
                                                    installName);
        if (!replace.has_value())
            return;
        dialog->accept();
        studio.installPack(QUrl::fromLocalFile(source), runtime->text(), title->currentText(), *replace, bundled->isChecked());
    });
    buttons->addWidget(cancel);
    buttons->addWidget(install);
    col->addLayout(buttons);
    showDialog(dialog);
}

void MainWindow::showPackResult(const QVariantMap &result) {
    auto *dialog = new QDialog(this);
    dialog->setObjectName("packResultDialog");
    const bool installed = !result["installedPath"].toString().isEmpty();
    const bool pkgSaved = !result["pkgPath"].toString().isEmpty();
    const bool saved = !result["path"].toString().isEmpty() || pkgSaved;
    dialog->setWindowTitle(installed ? P("Paczka zainstalowana")
                                   : saved ? P("Paczka zbudowana") : P("Paczka nie została zbudowana"));
    dialog->setMinimumWidth(640);
    auto *col = new QVBoxLayout(dialog);
    col->setSpacing(12);
    if (saved || installed)
        col->addWidget(label(P("Język: %1 · Pytania: %2 · Kategorie: %3")
                                 .arg(result["language"].toString())
                                 .arg(result["questions"].toInt())
                                 .arg(result["categories"].toInt()),
                             "accent"));
    if (!result["error"].toString().isEmpty()) {
        auto *error = label(result["error"].toString(), "issues");
        error->setTextFormat(Qt::PlainText);
        error->setWordWrap(true);
        col->addWidget(error);
    }
    if (pkgSaved && result["nativePkg"].toBool())
        col->addWidget(label("PKG · Quiz World · " + P("Gotowe: %1").arg(result["pkgQuestions"].toInt()), "muted"));
    if (result["skipped"].toInt() > 0)
        col->addWidget(label(P("Pominięto %1 pytań bez wybranego języka.").arg(result["skipped"].toInt()), "muted"));
    const auto excluded = result["excluded"].toList();
    if (!excluded.isEmpty()) {
        auto *intro = label(P("Pominięte pytania (%1). Wybierz pytanie, aby otworzyć je w edytorze.")
                                .arg(excluded.size()), "muted");
        intro->setWordWrap(true);
        col->addWidget(intro);
        auto *list = new QListWidget;
        list->setObjectName("buildExcludedQuestions");
        list->setAccessibleName(intro->text());
        list->setFixedHeight(160);
        for (const auto &value : excluded) {
            const auto row = value.toMap();
            const auto id = row["id"].toString();
            const auto question = row["text"].toString().simplified();
            const auto reason = row["reason"].toString();
            auto *item = new QListWidgetItem((question.isEmpty() ? id : question) + "  ·  " + reason.simplified(), list);
            item->setData(Qt::UserRole, id);
            item->setToolTip("<p>" + reason.toHtmlEscaped().replace('\n', "<br>") + "</p>");
        }
        const auto open = [this, dialog](QListWidgetItem *item) {
            if (dialog->isVisible()) {
                dialog->accept();
                editReportedQuestion(item->data(Qt::UserRole).toString());
            }
        };
        connect(list, &QListWidget::itemClicked, dialog, open);
        connect(list, &QListWidget::itemActivated, dialog, open);
        col->addWidget(list);
    }
    if (saved || installed) {
        QStringList destinations;
        if (!result["path"].toString().isEmpty())
            destinations << P("Zapisana paczka") + "\n" + QDir::toNativeSeparators(result["path"].toString());
        if (pkgSaved)
            destinations << T("PKG dla RPCS3/PS3") + " (RPCS3: File > Install Packages/Raps/Edats)" +
                                "\n" + QDir::toNativeSeparators(result["pkgPath"].toString());
        if (installed)
            destinations << P("Paczka w grze") + "\n" + QDir::toNativeSeparators(result["installedPath"].toString());
        if (!result["backupPath"].toString().isEmpty())
            destinations << P("Kopia poprzedniej wersji:") + "\n" +
                                QDir::toNativeSeparators(result["backupPath"].toString());
        auto *paths = new QPlainTextEdit(destinations.join("\n\n"));
        paths->setObjectName("packResultPaths");
        paths->setReadOnly(true);
        paths->setFixedHeight(65 + 52 * destinations.size());
        col->addWidget(paths);
    }
    if (installed)
        col->addWidget(label(P("Uruchom grę ponownie i wybierz paczkę w grze z pakietami quizów."), "muted"));
    auto *buttons = new QHBoxLayout;
    const auto url = QUrl(result["fileUrl"].toString());
    if (saved || installed) {
        auto *reveal = button(P("Pokaż folder"));
        connect(reveal, &QPushButton::clicked, this, [this, url] { studio.revealFile(url); });
        buttons->addWidget(reveal);
    }
    buttons->addStretch();
    if (installed) {
        auto *manage = button(P("Zarządzaj zainstalowanymi paczkami…"));
        manage->setObjectName("manageInstalledPacksFromResult");
        connect(manage, &QPushButton::clicked, dialog, [this, dialog] {
            dialog->accept();
            openInstalledPacks();
        });
        buttons->addWidget(manage);
    }
    if (!result["path"].toString().isEmpty() && !installed) {
        auto *install = button(P("Zainstaluj…"));
        connect(install, &QPushButton::clicked, dialog, [this, dialog, url] {
            dialog->accept();
            openInstall(url.toLocalFile());
        });
        buttons->addWidget(install);
    }
    auto *done = button(P("Gotowe"), "primary");
    connect(done, &QPushButton::clicked, dialog, &QDialog::accept);
    buttons->addWidget(done);
    col->addLayout(buttons);
    showDialog(dialog);
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (allowClose) {
        event->accept();
        return;
    }
    event->ignore();
    guard([this] {
        allowClose = true;
        QTimer::singleShot(0, this, &QWidget::close);
    });
}

QImage MainWindow::capture() {
    if (visibleDialog && QCoreApplication::arguments().contains("--show-mods"))
        return visibleDialog->grab().toImage();
    QImage image = grab().toImage();
    if (visibleDialog && visibleDialog->isVisible()) {
        QPainter p(&image);
        p.fillRect(image.rect(), QColor(21, 21, 39, 200));
        const QImage dialog = visibleDialog->grab().toImage();
        p.drawImage((image.width() - dialog.width()) / 2, (image.height() - dialog.height()) / 2, dialog);
    }
    return image;
}
