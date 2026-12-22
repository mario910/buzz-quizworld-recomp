#include "pronounce_dialog.h"
#include "controller.h"
#include "host_voice.h"
#include "media_preview.h"
#include "media_tools.h"
#include <QComboBox>
#include <QFileInfo>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QTextCursor>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>

namespace studio {
namespace {

QString HV(const char *text) { return QCoreApplication::translate("HostVoice", text); }

QStringList extractQuestionWords(const QString &text) {
    static const QRegularExpression re(QStringLiteral(R"([^\W\d_][^\W\d_'-]*)"),
                                       QRegularExpression::UseUnicodePropertiesOption);
    QStringList out;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto w = it.next().captured();
        if (!out.contains(w, Qt::CaseInsensitive))
            out << w;
    }
    return out;
}

QJsonObject readRulesTable(const QTableWidget *table) {
    QJsonObject obj;
    for (int r = 0; r < table->rowCount(); ++r) {
        const auto *kItem = table->item(r, 0);
        const auto *vItem = table->item(r, 1);
        const auto k = kItem ? kItem->text().trimmed() : QString();
        const auto v = vItem ? vItem->text().trimmed() : QString();
        if (!k.isEmpty() && !v.isEmpty())
            obj[k] = v;
    }
    return obj;
}

} // namespace

QDialog *createQuestionPronounceDialog(StudioController &studio, QWidget *parent,
                                       const std::function<void()> &openLanguageList,
                                       const QString &language) {
    const auto lang = language.isEmpty() ? studio.packLanguage() : language;
    QString qText, sayText;
    QVariantMap existingMap;
    if (lang == studio.packLanguage()) {
        const auto q = studio.current();
        qText = q.value(QStringLiteral("question")).toString();
        sayText = q.value(QStringLiteral("tts_text")).toString();
        existingMap = q.value(QStringLiteral("pronounce")).toMap();
    } else if (const auto q = studio.hostVoiceQuestion(lang)) {
        qText = q->text;
        sayText = q->ttsText;
        existingMap = q->pronounce.toVariantMap();
    }

    auto *dialog = new QDialog(parent);
    dialog->setObjectName(QStringLiteral("questionPronounceDialog"));
    dialog->setWindowTitle(HV("Wymowa pytania — BuzzToolkit"));
    dialog->setMinimumWidth(720);

    auto *layout = new QVBoxLayout(dialog);
    layout->setSpacing(10);

    auto *questionTitle = new QLabel(HV("Treść pytania:"));
    questionTitle->setObjectName(QStringLiteral("muted"));
    layout->addWidget(questionTitle);

    auto *questionDisplay = new QLabel(qText.isEmpty() ? HV("(Brak treści pytania)") : qText);
    questionDisplay->setWordWrap(true);
    questionDisplay->setTextInteractionFlags(Qt::TextSelectableByMouse);
    questionDisplay->setStyleSheet(
        QStringLiteral("background:#222239;border:1px solid #40405c;border-radius:6px;padding:8px;"));
    layout->addWidget(questionDisplay);

    auto *sayLabel = new QLabel(HV("Czytaj całe pytanie jako (opcjonalnie):"));
    sayLabel->setObjectName(QStringLiteral("muted"));
    layout->addWidget(sayLabel);

    auto *sayEdit = new QPlainTextEdit;
    sayEdit->setObjectName(QStringLiteral("pronounceSayEdit"));
    sayEdit->setPlaceholderText(HV("Pozostaw puste, aby czytać treść pytania z zamianą słów poniżej"));
    sayEdit->setPlainText(sayText);
    sayEdit->setFixedHeight(66);
    layout->addWidget(sayEdit);
    auto *pauseRow = new QHBoxLayout;
    auto *pauseHint = new QLabel(HV("Pauza w miejscu kursora (tylko głos hosta):"));
    pauseHint->setObjectName(QStringLiteral("muted"));
    pauseHint->setWordWrap(true);
    auto *pauseLength = new QDoubleSpinBox;
    pauseLength->setObjectName(QStringLiteral("pronouncePauseLength"));
    pauseLength->setRange(0.05, 5.0);
    pauseLength->setSingleStep(0.05);
    pauseLength->setDecimals(2);
    pauseLength->setValue(0.5);
    pauseLength->setSuffix(HV("%1 s").arg(QString()));
    auto *insertPause = new QPushButton(HV("Wstaw pauzę"));
    insertPause->setObjectName(QStringLiteral("pronounceInsertPause"));
    pauseRow->addWidget(pauseHint, 1);
    pauseRow->addWidget(pauseLength);
    pauseRow->addWidget(insertPause);
    layout->addLayout(pauseRow);
    QObject::connect(insertPause, &QPushButton::clicked, dialog, [=] {
        // A pause belongs to the narration text: start it from the question.
        if (sayEdit->toPlainText().trimmed().isEmpty()) {
            sayEdit->setPlainText(qText);
            auto end = sayEdit->textCursor();
            end.movePosition(QTextCursor::End);
            sayEdit->setTextCursor(end);
        }
        const double seconds = std::round(pauseLength->value() * 100) / 100;
        const auto marker = qFuzzyCompare(seconds, 0.5)
                                ? QStringLiteral("[pause]")
                                : QStringLiteral("[pause %1]").arg(QString::number(seconds, 'g', 3));
        auto cursor = sayEdit->textCursor();
        const auto doc = sayEdit->toPlainText();
        const int at = cursor.position();
        const bool spaceBefore = at > 0 && !doc.at(at - 1).isSpace();
        const bool spaceAfter = at < doc.size() && !doc.at(at).isSpace();
        cursor.insertText((spaceBefore ? QStringLiteral(" ") : QString()) + marker +
                          (spaceAfter ? QStringLiteral(" ") : QString()));
        sayEdit->setTextCursor(cursor);
        sayEdit->setFocus();
    });

    auto *rulesLabel = new QLabel(HV("Zamiany konkretnych słów dla tego pytania (słowo = wymawiaj jako):"));
    rulesLabel->setObjectName(QStringLiteral("muted"));
    layout->addWidget(rulesLabel);

    auto *table = new QTableWidget(0, 2);
    table->setObjectName(QStringLiteral("pronounceRulesTable"));
    table->setHorizontalHeaderLabels({HV("Słowo lub fraza"), HV("Wymawiaj jako (np. z akcentem)")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->setVisible(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setMinimumHeight(140);

    for (auto it = existingMap.constBegin(); it != existingMap.constEnd(); ++it) {
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(it.key()));
        table->setItem(row, 1, new QTableWidgetItem(it.value().toString()));
    }
    layout->addWidget(table);

    auto *ruleTools = new QHBoxLayout;
    auto *wordCombo = new QComboBox;
    wordCombo->setObjectName(QStringLiteral("pronounceQuestionWords"));
    for (const auto &w : extractQuestionWords(qText))
        wordCombo->addItem(w);
    auto *addWord = new QPushButton(HV("Dodaj słowo z pytania"));
    addWord->setObjectName(QStringLiteral("pronounceAddWord"));
    addWord->setEnabled(wordCombo->count() > 0);
    auto *addRow = new QPushButton(HV("+ Dodaj wiersz"));
    addRow->setObjectName(QStringLiteral("pronounceAddRule"));
    auto *removeRow = new QPushButton(HV("Usuń zaznaczone"));
    removeRow->setObjectName(QStringLiteral("pronounceRemoveRule"));
    ruleTools->addWidget(wordCombo, 1);
    ruleTools->addWidget(addWord);
    ruleTools->addWidget(addRow);
    ruleTools->addWidget(removeRow);
    layout->addLayout(ruleTools);

    auto *previewHead = new QHBoxLayout;
    auto *previewLabel = new QLabel(HV("Podgląd tekstu przekazywanego do głosu (%1):").arg(hostVoice::packLanguageCode(lang)));
    previewLabel->setObjectName(QStringLiteral("muted"));
    auto *previewBtn = new QPushButton(HV("Odśwież podgląd"));
    previewBtn->setObjectName(QStringLiteral("pronouncePreviewButton"));
    auto *langListBtn = new QPushButton(HV("Lista słów języka…"));
    langListBtn->setObjectName(QStringLiteral("pronounceOpenLanguageList"));
    previewHead->addWidget(previewLabel, 1);
    previewHead->addWidget(previewBtn);
    previewHead->addWidget(langListBtn);
    layout->addLayout(previewHead);

    auto *previewOut = new QLabel(QStringLiteral("…"));
    previewOut->setObjectName(QStringLiteral("pronouncePreviewOutput"));
    previewOut->setWordWrap(true);
    previewOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
    previewOut->setStyleSheet(
        QStringLiteral("background:#1c1c30;border:1px solid #353552;border-radius:6px;padding:8px;"));
    layout->addWidget(previewOut);

    auto *speakRow = new QHBoxLayout;
    auto *speakBtn = new QPushButton(HV("Odsłuchaj (BuzzToolkit)"));
    speakBtn->setObjectName(QStringLiteral("pronounceSpeakButton"));
    auto *speakStatus = new QLabel;
    speakStatus->setObjectName(QStringLiteral("muted"));
    speakStatus->setWordWrap(true);
    speakRow->addWidget(speakBtn);
    speakRow->addWidget(speakStatus, 1);
    layout->addLayout(speakRow);

    auto *buttons = new QDialogButtonBox;
    auto *cancelBtn = buttons->addButton(QCoreApplication::translate("Main", "Anuluj"), QDialogButtonBox::RejectRole);
    auto *saveBtn = buttons->addButton(HV("Zapisz wymowę"), QDialogButtonBox::AcceptRole);
    saveBtn->setObjectName(QStringLiteral("pronounceSaveButton"));
    saveBtn->setProperty("primary", true);
    layout->addWidget(buttons);

    const auto insertRuleRow = [=](const QString &word) {
        if (!word.trimmed().isEmpty()) {
            for (int r = 0; r < table->rowCount(); ++r) {
                const auto *kItem = table->item(r, 0);
                if (kItem && kItem->text().trimmed().compare(word.trimmed(), Qt::CaseInsensitive) == 0) {
                    table->setCurrentCell(r, 1);
                    if (auto *vItem = table->item(r, 1))
                        table->editItem(vItem);
                    return;
                }
            }
        }
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(word));
        table->setItem(row, 1, new QTableWidgetItem(word));
        table->setCurrentCell(row, 1);
        table->editItem(table->item(row, 1));
    };
    QObject::connect(addRow, &QPushButton::clicked, dialog, [=] { insertRuleRow(QString()); });
    QObject::connect(addWord, &QPushButton::clicked, dialog, [=] {
        if (wordCombo->count() > 0)
            insertRuleRow(wordCombo->currentText());
    });
    QObject::connect(removeRow, &QPushButton::clicked, dialog, [=] {
        const int row = table->currentRow();
        if (row >= 0)
            table->removeRow(row);
    });

    const auto previewSeq = std::make_shared<int>(0);
    const auto refreshPreview = [=] {
        const auto toolkit = hostVoice::toolkitDir();
        if (!hostVoice::isValidToolkitDir(toolkit)) {
            previewOut->setText(HV("Skonfiguruj folder BuzzToolkit w oknie Głos hosta (BuzzToolkit)…, aby zobaczyć podgląd wymowy."));
            return;
        }
        const int seq = ++(*previewSeq);
        const auto rules = readRulesTable(table);
        const auto say = sayEdit->toPlainText().trimmed();
        auto *watcher = new QFutureWatcher<hostVoice::PronunciationPreview>(dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, dialog, [=] {
            const auto res = watcher->result();
            watcher->deleteLater();
            if (seq != *previewSeq)
                return;
            if (!res.error.isEmpty()) {
                previewOut->setText(res.error);
                return;
            }
            QStringList lines;
            lines << HV("Po zamianach pytania: %1").arg(res.spoken);
            lines << HV("Tekst dla modelu (%1 · liczby: %2): %3").arg(res.ttsTag, res.numbers, res.prepared);
            if (!res.unmatched.isEmpty())
                lines << HV("Niepasujące słowa (brak w treści pytania): %1").arg(res.unmatched.join(QStringLiteral(", ")));
            if (!res.problems.isEmpty())
                lines << HV("Błędy w pliku języka: %1").arg(res.problems.join(QStringLiteral("; ")));
            previewOut->setText(lines.join('\n'));
        });
        watcher->setFuture(QtConcurrent::run([toolkit, lang, qText, rules, say] {
            return hostVoice::previewPronunciation(toolkit, lang, qText, rules, say);
        }));
    };

    auto *debounce = new QTimer(dialog);
    debounce->setSingleShot(true);
    debounce->setInterval(250);
    QObject::connect(debounce, &QTimer::timeout, dialog, refreshPreview);
    QObject::connect(sayEdit, &QPlainTextEdit::textChanged, dialog, [debounce] { debounce->start(); });
    QObject::connect(table, &QTableWidget::cellChanged, dialog, [debounce] { debounce->start(); });
    QObject::connect(previewBtn, &QPushButton::clicked, dialog, refreshPreview);

    const auto previewPending = std::make_shared<bool>(false);

    // The host voice of this language: the saved profile, or the first trained
    // model for the language in BuzzToolkit.
    const auto voiceSettings = [lang](QString *toolkitOut, QString *pythonOut) {
        const auto toolkit = hostVoice::toolkitDir();
        const auto python = hostVoice::configuredPython(toolkit);
        auto settings = hostVoice::savedProfile(lang);
        if (settings.modelDir.isEmpty() && settings.reference.isEmpty()) {
            const auto cat = hostVoice::listVoices(toolkit, lang);
            const auto targetPack = hostVoice::packLanguageCode(lang);
            for (const auto &v : cat.voices) {
                if (v.lang == targetPack || (targetPack == QStringLiteral("GBR") && v.lang == QStringLiteral("INE"))) {
                    settings.modelId = v.id;
                    settings.modelDir = v.modelDir;
                    settings.reference = v.reference;
                    break;
                }
            }
        }
        *toolkitOut = toolkit;
        *pythonOut = python;
        if (!hostVoice::isValidToolkitDir(toolkit) || python.isEmpty() || !settings.ready())
            return std::optional<hostVoice::HostVoiceSettings>();
        return std::optional<hostVoice::HostVoiceSettings>(settings);
    };
    const auto noVoiceText = HV("Najpierw wybierz BuzzToolkit i model głosu w oknie Głos hosta (BuzzToolkit)…");

    QObject::connect(&studio, &StudioController::hostVoiceFinished, dialog,
                     [=](const QString &preview, int, int, bool cancelled, const QStringList &errors) {
        if (!*previewPending)
            return;
        *previewPending = false;
        speakBtn->setEnabled(true);
        if (!errors.isEmpty()) {
            speakStatus->setText(errors.first());
            if (!preview.isEmpty())
                QFile::remove(preview);
        } else if (!preview.isEmpty() && !cancelled) {
            speakStatus->setText(HV("Gotowe."));
            auto *player = new MediaPreviewDialog(preview, HV("Odsłuch wymowy"), false, configuredMediaFfmpeg(), dialog);
            player->setAttribute(Qt::WA_DeleteOnClose);
            player->open();
            QObject::connect(player, &QObject::destroyed, [preview] { QFile::remove(preview); });
        } else if (!preview.isEmpty()) {
            QFile::remove(preview);
        }
    });

    QObject::connect(speakBtn, &QPushButton::clicked, dialog, [=, &studio] {
        QString toolkit, python;
        auto settings = voiceSettings(&toolkit, &python);
        if (!settings) {
            speakStatus->setText(noVoiceText);
            return;
        }
        settings->verify = false; // Fast single-take preview.
        const auto rules = readRulesTable(table);
        const auto say = sayEdit->toPlainText().trimmed();
        if (!studio.startHostVoice(toolkit, python, lang, *settings, StudioController::NarrationScope::Preview, say,
                                   rules)) {
            speakStatus->setText(HV("Nie można uruchomić syntezy mowy."));
            return;
        }
        *previewPending = true;
        speakBtn->setEnabled(false);
        speakStatus->setText(HV("Generowanie próbki…"));
    });

    QObject::connect(langListBtn, &QPushButton::clicked, dialog, [=, &studio] {
        studio.updateQuestionPronunciation(lang, sayEdit->toPlainText().trimmed(), readRulesTable(table));
        dialog->accept();
        if (openLanguageList)
            openLanguageList();
    });

    QObject::connect(dialog, &QDialog::finished, dialog, [=, &studio] {
        if (*previewPending)
            studio.cancelHostVoice();
    });
    QObject::connect(cancelBtn, &QPushButton::clicked, dialog, &QDialog::reject);
    QObject::connect(saveBtn, &QPushButton::clicked, dialog, [=, &studio] {
        studio.updateQuestionPronunciation(lang, sayEdit->toPlainText().trimmed(), readRulesTable(table));
        dialog->accept();
    });

    refreshPreview();
    return dialog;
}

} // namespace studio
