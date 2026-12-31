#include "../../port/online_config.h"
#include "rpcn_account.h"
#include "windows_child_process.h"
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QTimer>
#include <QDir>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
QString T(const char *text) {
    return QCoreApplication::translate("BuzzSetup", text);
}

class Online final : public QDialog {
    QProcess worker;
    QString game, account;
    QByteArray saved, pending;
    QVBoxLayout layout{this};
    QWidget login, social;
    QLineEdit id, password, token, email, repeat, target;
    QCheckBox remember;
    QLabel status, title;
    QTreeWidget list;
    QPushButton *submit, *toggle, *resend, *forget, *accept, *remove, *play;
    bool signup = false, running = false, waiting = false, authenticated = false;
    QString result;

    template <typename F> QPushButton *button(QLayout &row, QString text, F action, bool primary = false) {
        auto b = new QPushButton(text);
        if (primary)
            b->setObjectName("primary");
        b->setAutoDefault(false);
        row.addWidget(b);
        connect(b, &QPushButton::clicked, this, action);
        return b;
    }

    QJsonObject profile() const { return QJsonDocument::fromJson(saved).object(); }
    void placeholders() {
        const bool match = !signup && !saved.isEmpty() && id.text() == profile()["name"].toString();
        for (auto field : {&password, &token})
            field->setPlaceholderText(match ? QStringLiteral("••••••••") : QString());
    }
    void form(bool create) {
        signup = create;
        authenticated = false;
        title.setWordWrap(false);
        title.setText(create ? T("Create account") : T("Sign in"));
        auto fields = static_cast<QFormLayout *>(password.parentWidget()->layout());
        for (auto field : {&email, &repeat, &token}) {
            bool visible = field == &token ? !create : create;
            field->setVisible(visible);
            fields->labelForField(field)->setVisible(visible);
        }
        password.clear();
        token.clear();
        email.clear();
        repeat.clear();
        remember.setVisible(!create);
        remember.setChecked(!saved.isEmpty() && id.text() == profile()["name"].toString());
        forget->setVisible(!create && !saved.isEmpty());
        resend->setVisible(!create);
        submit->setText(title.text());
        toggle->setText(create ? T("Back") : T("Create account"));
        placeholders();
        social.hide();
        login.show();
        status.setText(T("Use your RPCN password, not your PlayStation password."));
    }

    void request(QString action) {
        if (worker.state() != QProcess::NotRunning || waiting)
            return;
        account = id.text().trimmed();
        auto pass = password.text(), code = token.text().trimmed();
        if (!signup && !saved.isEmpty() && account == profile()["name"].toString()) {
            if (pass.isEmpty())
                pass = profile()["password"].toString();
            if (code.isEmpty())
                code = profile()["token"].toString();
        }
        if (!valid(account) || pass.isEmpty() ||
            (signup && (!email.text().contains('@') || repeat.text() != pass)) ||
            (action == "login" && !code.isEmpty() &&
             !QRegularExpression("^[A-Z0-9]{16}$").match(code).hasMatch())) {
            status.setText(T("Check the ID, password, email or token."));
            return;
        }
        if (action != "login" && !confirm(submitAction(action), account))
            return;
        QJsonObject payload{{"name", account}, {"password", pass}, {"token", code}};
        if (remember.isChecked() && action == "login")
            pending = QJsonDocument(payload).toJson(QJsonDocument::Compact);
        payload["action"] = action;
        payload["email"] = email.text().trimmed();
        payload["game"] = game;
        password.clear();
        repeat.clear();
        token.clear();
        result.clear();
        login.setEnabled(false);
        waiting = true;
        status.setText(T("Connecting…"));
        worker.start();
        worker.write(QJsonDocument(payload).toJson(QJsonDocument::Compact) + '\n');
    }

    static QString submitAction(const QString &action) {
        return action == "create" ? T("Create account") : T("Resend token");
    }
    static bool valid(const QString &name) {
        return QRegularExpression("^[A-Za-z][A-Za-z0-9_-]{2,15}$").match(name).hasMatch();
    }
    bool confirm(const QString &action, const QString &name) {
        QMessageBox box(QMessageBox::Question, "RPCN", action + " · " + name + "?", QMessageBox::NoButton,
                        this);
        box.setStyleSheet("QMessageBox {background:#222239;}");
        auto yes = box.addButton(action, QMessageBox::AcceptRole);
        box.setDefaultButton(box.addButton(T("Cancel"), QMessageBox::RejectRole));
        box.exec();
        return box.clickedButton() == yes;
    }
    void command(QString action, QString name = {}) {
        if (waiting || !authenticated)
            return;
        waiting = true;
        social.setEnabled(false);
        status.setText(T("Connecting…"));
        worker.write(QJsonDocument(QJsonArray{action, name}).toJson(QJsonDocument::Compact) + '\n');
    }
    QString kind() const {
        return list.currentItem() ? list.currentItem()->data(0, Qt::UserRole).toString() : QString();
    }
    void selection() {
        accept->setVisible(kind() == "incoming");
        remove->setVisible(!kind().isEmpty());
        remove->setText(kind() == "friend" ? T("Remove friend")
                        : kind() == "sent" ? T("Cancel request")
                                           : T("Decline"));
    }
    void friends(const QJsonArray &rows) {
        if (!authenticated) {
            authenticated = true;
            waiting = false;
            login.hide();
            title.setText(T("Friends") + " · " + account);
            title.setWordWrap(true);
            social.show();
            social.setEnabled(true);
            status.setText((!buzz_revival::endpoint() || play->isEnabled()) ? T("Connected to RPCN")
                                             : T("Prepare the game to play online."));
            if (!pending.isEmpty()) {
                if (pending == saved || rpcnAccount::access(rpcnAccount::Save, pending))
                    saved = pending;
                else
                    status.setText(T("Could not save the account in the system keychain."));
            } else if (!saved.isEmpty() && account == profile()["name"].toString())
                erase();
            pending.clear();
        }
        auto selected = list.currentItem() ? list.currentItem()->text(0) : QString();
        list.clear();
        for (const auto &row : rows) {
            const auto columns = row.toArray();
            const auto type = columns.at(1).toString();
            int state = columns.at(2).toInt();
            QString label = type == "incoming" ? T("Request received")
                            : type == "sent"   ? T("Request sent")
                            : state == 1       ? QStringLiteral("Quiz World")
                            : state            ? T("Online")
                                               : T("Offline");
            auto item = new QTreeWidgetItem(&list, QStringList{columns.at(0).toString(), label});
            item->setData(0, Qt::UserRole, type);
            if (state || type == "incoming")
                item->setForeground(1, QColor("#86e5ce"));
            if (item->text(0) == selected)
                list.setCurrentItem(item);
        }
        selection();
    }
    void erase() {
        if (!rpcnAccount::access(rpcnAccount::Forget, saved)) {
            status.setText(T("Could not remove the saved account."));
            return;
        }
        saved.clear();
        if (!authenticated) {
            id.clear();
            form(false);
        }
    }

    void read() {
        while (worker.canReadLine()) {
            const auto msg = QJsonDocument::fromJson(worker.readLine()).array();
            const auto event = msg.at(0).toString();
            if (event == "friends")
                friends(msg.at(1).toArray());
            else if (event == "playing") {
                running = true;
                status.setText(T("Keep this window open while playing."));
            } else if (event == "done" || (event == "denied" && authenticated)) {
                if (msg.at(1).toString() == "add")
                    target.clear();
                status.setText(event == "done" ? T("Connected to RPCN")
                                               : T("Check the RPCN ID and friend requests."));
                waiting = false;
                social.setEnabled(true);
            } else if (event == "created" || event == "resent")
                result = T("Check your email for the token.");
            else if (event == "logout" || event == "closed")
                result = T("Signed out");
            else if (event == "denied") {
                const int code = msg.at(1).toInt();
                result = code == 6                  ? T("Already signed in. Close the other session.")
                         : code == 4                ? T("Try again later.")
                         : code == 11 || code == 13 ? T("This ID or email is already in use.")
                                                    : T("Check the ID, password, email or token.");
            } else
                result = T("RPCN connection failed. Check your connection and try again.");
        }
    }
    void finished() {
        if (worker.isOpen())
            read();
        running = waiting = false;
        pending.clear();
        // The launcher starts a fresh worker for each login. Keep the same
        // cooldown as the long-lived in-game worker across failed attempts.
        QTimer::singleShot(3000, this, [this] {
            if (worker.state() == QProcess::NotRunning) login.setEnabled(true);
        });
        list.clear();
        target.clear();
        form(false);
        status.setText(result.isEmpty() ? T("RPCN connection failed. Check your connection and try again.")
                                        : result);
    }

  public:
    Online(QWidget *parent, QString path, const QProcessEnvironment &env) : QDialog(parent), game(path) {
        setWindowTitle("Buzz!  ·  RPCN");
        setObjectName("rpcn");
        setMinimumWidth(480);
        layout.setContentsMargins(24, 22, 24, 20);
        layout.setSpacing(12);
        auto brand = new QLabel("BUZZ!    /    RPCN");
        brand->setObjectName("brand");
        layout.addWidget(brand);
        title.setObjectName("title");
        layout.addWidget(&title);
        layout.addWidget(&login);
        layout.addWidget(&social);
        status.setWordWrap(true);
        status.setObjectName("muted");
        layout.addWidget(&status);
        layout.setAlignment(&title, Qt::AlignVCenter);
        auto entry = new QVBoxLayout(&login);
        entry->setContentsMargins(0, 0, 0, 0);
        auto panel = new QWidget;
        auto fields = new QFormLayout(panel);
        fields->setContentsMargins(0, 0, 0, 0);
        fields->setVerticalSpacing(10);
        fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        fields->addRow("RPCN ID", &id);
        id.setMaxLength(64);
        fields->addRow(T("Email"), &email);
        fields->addRow(T("Password"), &password);
        fields->addRow(T("Repeat password"), &repeat);
        fields->addRow(T("Email token"), &token);
        for (auto field : {&password, &repeat, &token})
            field->setEchoMode(QLineEdit::Password);
        entry->addWidget(panel);
        fields->setRowWrapPolicy(QFormLayout::WrapLongRows);
        remember.setText(T("Remember account on this device"));
        entry->addWidget(&remember);
        submit = button(*entry, {}, [this] { request(signup ? "create" : "login"); }, true);
        auto links = new QHBoxLayout;
        entry->addLayout(links);
        toggle = button(*links, {}, [this] { form(!signup); });
        resend = button(*links, T("Resend token"), [this] { request("resend"); });
        forget = button(*entry, T("Forget account"), [this] {
            if (confirm(forget->text(), profile()["name"].toString()))
                erase();
        });
        connect(&id, &QLineEdit::textChanged, this, [this] { placeholders(); });
        connect(&id, &QLineEdit::textEdited, this, [this] {
            if (!saved.isEmpty())
                remember.setChecked(id.text() == profile()["name"].toString());
        });
        connect(&token, &QLineEdit::returnPressed, submit, &QPushButton::click);
        auto page = new QVBoxLayout(&social);
        page->setContentsMargins(0, 0, 0, 0);
        auto add = new QHBoxLayout;
        page->addLayout(add);
        target.setPlaceholderText("RPCN ID");
        target.setMaxLength(64);
        add->addWidget(&target);
        button(*add, T("Send request"), [this] {
            const auto name = target.text().trimmed();
            if (!valid(name) || name.compare(account, Qt::CaseInsensitive) == 0)
                status.setText(T("Check the RPCN ID and friend requests."));
            else if (confirm(T("Send request"), name))
                command("add", name);
        });
        list.setRootIsDecorated(false);
        list.setColumnCount(2);
        list.setColumnWidth(0, 185);
        list.setHeaderLabels({"RPCN ID", T("Status")});
        list.setMinimumHeight(222);
        list.setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        page->addWidget(&list);
        auto buttons = new QHBoxLayout;
        page->addLayout(buttons);
        accept = button(*buttons, T("Accept"), [this] {
            const auto name = list.currentItem()->text(0);
            if (confirm(accept->text(), name))
                command("accept", name);
        });
        remove = button(*buttons, {}, [this] {
            const auto name = list.currentItem()->text(0);
            const auto action = kind() == "friend" ? "remove" : kind() == "sent" ? "cancel" : "decline";
            if (confirm(remove->text(), name))
                command(action, name);
        });
        connect(&list, &QTreeWidget::currentItemChanged, this, [this] { selection(); });
        play = button(*page, T("Play online"), [this] { command("play"); }, true);
        play->setVisible(buzz_revival::endpoint().has_value());
        play->setEnabled(buzz_revival::endpoint() && !game.isEmpty() && QFileInfo(game).isExecutable() &&
                         QFileInfo(QFileInfo(game).dir().filePath("runtime/EBOOT.elf")).isFile());
        button(*page, T("Sign out"), [this] { command("logout"); });
        configureWindowsChild(worker);
        worker.setProcessEnvironment(env);
        worker.setStandardErrorFile(QProcess::nullDevice());
        worker.setWorkingDirectory(QCoreApplication::applicationDirPath());
        auto binary = QCoreApplication::applicationDirPath() + "/BuzzRpcnService";
#ifdef Q_OS_WIN
        binary += ".exe";
#endif
        worker.setProgram(binary);
        connect(&worker, &QProcess::readyReadStandardOutput, this, [this] { read(); });
        connect(&worker, &QProcess::finished, this, [this] { finished(); });
        connect(&worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart)
                finished();
        });
        rpcnAccount::access(rpcnAccount::Load, saved);
        id.setText(profile()["name"].toString());
        form(false);
        if (!QFileInfo(binary).isExecutable()) {
            login.setEnabled(false);
            status.setText(T("The RPCN component is missing. Reinstall BuzzSetup."));
        }
    }
    void reject() override {
        if (running) {
            status.setText(T("Keep this window open while playing."));
            return;
        }
        if (worker.state() != QProcess::NotRunning) {
            worker.closeWriteChannel();
            if (!worker.waitForFinished(1500)) {
                worker.kill();
                worker.waitForFinished(1000);
            }
        }
        QDialog::reject();
    }
};
} // namespace
void showRpcn(QWidget *parent, const QString &game, const QProcessEnvironment &env) {
    Online dialog(parent, game, env);
    dialog.exec();
}
