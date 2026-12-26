#pragma once
#include "ps3_source.h"
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <functional>

namespace studio::gallery {
inline bool missing(const QJsonObject &m) {
    return m.contains("blocked") && m.contains("resources") && m["type"] != "studio";
}

class ModDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        QStyledItemDelegate::paint(p, opt, index);
        if (!missing(index.data(Qt::UserRole).toJsonObject()))
            return;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor("#ffd166"), 2));
        p->drawRoundedRect(opt.rect.adjusted(1, 1, -1, -1), 8, 8);
        p->restore();
    }
};

inline QString identify(const QJsonArray &fields, QString code, QString title) {
    QString fallback;
    title.remove(QRegularExpression("[^a-zA-Z0-9]"));
    for (auto v : fields) {
        auto f = v.toObject();
        if (f["kind"] != "disc")
            continue;
        if (!code.isEmpty() && f["titles"].toString().split('|').contains(code))
            return f["id"].toString();
        QString match = f["match"].toString();
        match.remove(QRegularExpression("[^a-zA-Z0-9]"));
        if (!match.isEmpty() && title.contains(match, Qt::CaseInsensitive))
            fallback = f["id"].toString();
    }
    return fallback;
}

struct Selection {
    QJsonObject inputs;
    bool exportFile = false;
};

// Values in inputs are the original tool source ids. Only the picker can
// supply a filesystem path. Preview callbacks return labels and pixels.
inline int choose(QDialog &wizard, const QJsonArray &fields, const QString &title,
                  const std::function<QString(QString)> &text,
                  const std::function<QJsonArray(QJsonObject)> &preview, const QString &install,
                  const QString &save, const QString &cancel, const QString &undo, Selection &result) {
    wizard.resize(860, 690);
    auto *layout = new QVBoxLayout(&wizard);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(10);
    auto label = [](QString s) {
        auto *l = new QLabel(s);
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        return l;
    };
    auto *header = label(title);
    header->setStyleSheet("font-size:21px;font-weight:bold");
    layout->addWidget(header);
    layout->addWidget(label(text("hint")));
    auto *row = new QHBoxLayout;
    auto *browse = new QPushButton("+  " + text("addiso"));
    browse->setObjectName("addDiscs");
    auto *reset = new QPushButton(text("clear"));
    row->addWidget(browse);
    row->addWidget(reset);
    row->addStretch();
    auto *choice = new QComboBox(&wizard);
    QString selection, mode;
    for (auto v : fields) {
        auto f = v.toObject();
        if (f["gallery"] == "1")
            selection = f["id"].toString();
        if (f["kind"] == "choice") {
            mode = f["id"].toString();
            for (auto option : f["options"].toString().split('|')) {
                auto name = text(option.toLower());
                choice->addItem(name.isEmpty() ? option : name, option);
            }
            choice->setCurrentIndex(qMax(0, choice->findData(f["default"].toString())));
        }
    }
    if (!mode.isEmpty()) {
        row->addWidget(label(text(mode)));
        row->addWidget(choice);
    } else
        choice->hide();
    layout->addLayout(row);
    auto *explanation = label({});
    layout->addWidget(explanation);
    auto describeMode = [&] {
        const auto key = choice->currentData().toString().toLower() + "_help";
        explanation->setText(text(key));
        explanation->setVisible(!mode.isEmpty() && !explanation->text().isEmpty());
        explanation->setStyleSheet(choice->currentIndex() == 0 ? "color:#c6c2dd" : "color:#ffd166");
    };
    QObject::connect(choice, &QComboBox::currentIndexChanged, &wizard, describeMode);
    describeMode();
    auto *discs = label({});
    discs->setStyleSheet("color:#a6e7d0");
    layout->addWidget(discs);
    auto *bar = new QHBoxLayout;
    auto *count = label({});
    auto *all = new QPushButton(text("all"));
    auto *none = new QPushButton(text("none"));
    bar->addWidget(count, 1);
    bar->addWidget(all);
    bar->addWidget(none);
    layout->addLayout(bar);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet("QScrollArea {background:#151525}");
    layout->addWidget(scroll, 1);
    auto *footer = new QHBoxLayout;
    if (!undo.isEmpty()) {
        auto *back = new QPushButton(undo);
        footer->addWidget(back);
        QObject::connect(back, &QPushButton::clicked, &wizard, [&] { wizard.done(3); });
    }
    footer->addStretch();
    auto *cancelButton = new QPushButton(cancel);
    auto *exportButton = new QPushButton(save);
    auto *apply = new QPushButton(install);
    apply->setObjectName("installSelection");
    apply->setStyleSheet("QPushButton:enabled{background:#694ccc;color:white;font-weight:bold}");
    footer->addWidget(cancelButton);
    footer->addWidget(exportButton);
    footer->addWidget(apply);
    layout->addLayout(footer);
    QMap<QString, QString> names;
    QList<QToolButton *> tiles;
    auto selected = [&] {
        QStringList ids;
        for (auto *tile : tiles)
            if (tile->isChecked())
                ids.append(tile->objectName());
        return ids;
    };
    auto update = [&] {
        int available = 0, installed = 0;
        for (auto *tile : tiles) {
            available += tile->isEnabled();
            installed += tile->property("installed").toBool();
        }
        const int n = selected().size();
        count->setText(text("selected") + "  " + QString::number(n) + " / " + QString::number(available) +
                       "      •      " + text("installed") + "  " + QString::number(installed));
        all->setEnabled(n < available);
        none->setEnabled(n > 0);
        apply->setEnabled(n > 0);
        exportButton->setEnabled(n > 0);
    };
    auto reload = [&] {
        reset->setEnabled(!names.isEmpty());
        discs->setText(names.values().join("     •     "));
        discs->setVisible(!names.isEmpty());
        auto inputs = result.inputs;
        if (!mode.isEmpty())
            inputs[mode] = choice->currentData().toString();
        inputs[selection] = "";
        QJsonArray items;
        try {
            items = preview(inputs);
        } catch (const std::exception &e) {
            QMessageBox::warning(&wizard, title, QString::fromUtf8(e.what()));
        }
        auto *pane = new QWidget;
        pane->setStyleSheet("QWidget#tiles {background:#151525}");
        pane->setObjectName("tiles");
        const auto oldSelection = selected();
        QSet<QString> previouslyAvailable;
        for (auto *tile : tiles)
            if (tile->isEnabled())
                previouslyAvailable.insert(tile->objectName());
        auto *grid = new QGridLayout(pane);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setAlignment(Qt::AlignTop);
        tiles.clear();
        // Keep selectable items first and show unavailable entries below them.
        for (int group = 0; group < 3; ++group)
            for (auto v : items) {
                auto item = v.toObject();
                bool enabled = item["available"].toBool(), installed = item["installed"].toBool();
                if (group != (enabled ? 0 : installed ? 1 : 2))
                    continue;
                auto id = item["id"].toString();
                auto *tile = new QToolButton;
                tile->setObjectName(id);
                tile->setProperty("installed", installed);
                tile->setCheckable(true);
                tile->setEnabled(enabled);
                tile->setChecked(enabled && (!previouslyAvailable.contains(id) || oldSelection.contains(id)));
                tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
                tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                tile->setFixedHeight(112);
                tile->setIconSize(QSize(64, 64));
                auto pixels = QByteArray::fromBase64(item["rgba"].toString().toLatin1());
                if (pixels.size() == 64 * 64 * 4) {
                    auto pix = QPixmap::fromImage(QImage(reinterpret_cast<const uchar *>(pixels.constData()),
                                                         64, 64, QImage::Format_RGBA8888)
                                                      .copy());
                    QIcon icon(pix);
                    icon.addPixmap(pix, QIcon::Disabled);
                    tile->setIcon(icon);
                }
                tile->setStyleSheet(
                    "QToolButton{background:#262440;color:#eeeaff;border:2px solid "
                    "#3c3959;border-radius:10px;padding:4px}"
                    "QToolButton:checked{background:#43366d;border-color:#ac90ff}QToolButton:hover{border-"
                    "color:white}"
                    "QToolButton:disabled{background:#1d1c30;color:#aba9c1;border-color:#302f48}");
                auto source = item["source"].toString();
                auto render = [tile, id, installed, enabled, source, &text] {
                    tile->setText((tile->isChecked() ? QString("✓  ") : QString()) + id +
                                  (installed ? "\n" + text("installed")
                                   : enabled ? QString()
                                             : "\n" + text("needdisc") + "\n" + source));
                };
                render();
                QObject::connect(tile, &QToolButton::toggled, &wizard, [&, render] {
                    render();
                    update();
                });
                grid->addWidget(tile, tiles.size() / 5, tiles.size() % 5);
                tiles.append(tile);
            }
        scroll->setWidget(pane);
        update();
    };
    QObject::connect(all, &QPushButton::clicked, &wizard, [&] {
        for (auto *t : tiles)
            if (t->isEnabled())
                t->setChecked(true);
    });
    QObject::connect(none, &QPushButton::clicked, &wizard, [&] {
        for (auto *t : tiles)
            t->setChecked(false);
    });
    QObject::connect(reset, &QPushButton::clicked, &wizard, [&] {
        names.clear();
        result.inputs = {};
        reload();
    });
    QObject::connect(browse, &QPushButton::clicked, &wizard, [&] {
        auto files = QFileDialog::getOpenFileNames(&wizard, title, {}, "PS3 (*.iso *.ISO PARAM.SFO)");
        if (files.isEmpty())
            return;
        for (auto path : files) {
            try {
                auto [code, name] = ps3::discIdentity(path);
                auto key = identify(fields, code, name);
                if (key.isEmpty())
                    throw std::runtime_error(text("unsupported").toStdString());
                names[key] = name + "  ·  " + code;
                result.inputs[key] = path;
            } catch (const std::exception &e) {
                QMessageBox::warning(&wizard, title,
                                     QFileInfo(path).fileName() + "\n" + QString::fromUtf8(e.what()));
            }
        }
        reload();
    });
    QObject::connect(cancelButton, &QPushButton::clicked, &wizard, &QDialog::reject);
    auto finish = [&](bool saveFile) {
        result.inputs[selection] = selected().join(',');
        if (!mode.isEmpty())
            result.inputs[mode] = choice->currentData().toString();
        result.exportFile = saveFile;
        wizard.accept();
    };
    QObject::connect(apply, &QPushButton::clicked, &wizard, [&] { finish(false); });
    QObject::connect(exportButton, &QPushButton::clicked, &wizard, [&] { finish(true); });
    reload();
    return wizard.exec();
}
} // namespace studio::gallery
