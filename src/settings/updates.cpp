#include "updates.h"
#include "ui/panelstyle.h"
#include <QAccessible>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <windows.h>

namespace
{
QString helper()
{
    return qEnvironmentVariable("DESKTOOLS_RELEASE_HELPER");
}

QLabel *label(const QString &text, const char *style = nullptr)
{
    auto *widget = new QLabel(text);
    widget->setTextFormat(Qt::PlainText);
    widget->setWordWrap(true);
    if (style)
        widget->setObjectName(style);
    return widget;
}

QPushButton *actionButton(const QString &text, bool primary = false)
{
    auto *button = new QPushButton(text);
    if (primary)
        button->setObjectName("accent");
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QString sizeLabel(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
}

} // namespace

UpdateController::UpdateController(QSettings &settings, std::function<QString()> restart,
                                   std::function<void(const QString &, bool)> notify, QObject *parent)
    : QObject(parent), settings(settings), restart(std::move(restart)), notify(std::move(notify))
{
}

UpdateController::~UpdateController()
{
    for (auto *process : findChildren<QProcess *>(QString{}, Qt::FindDirectChildrenOnly))
        disconnect(process, nullptr, this, nullptr);
}

void UpdateController::run(const QStringList &args, Completion done, Progress progress)
{
    auto *process = new QProcess(this);
    process->setProgram(helper());
    process->setArguments(args);
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    auto drain = [process, progress] {
        while (process->canReadLine())
        {
            const auto response = QJsonDocument::fromJson(process->readLine()).object();
            if (response.value("progress").toDouble(-1) >= 0 || !response.value("phase").toString().isEmpty())
            {
                if (progress)
                    progress(response);
            }
            else if (response.contains("ok"))
                process->setProperty("result", response.toVariantMap());
        }
    };
    auto complete = [process, done = std::move(done), drain]() {
        if (process->property("completed").toBool())
            return;
        process->setProperty("completed", true);
        drain();
        auto response = QJsonObject::fromVariantMap(process->property("result").toMap());
        if (response.isEmpty())
            response = {{"ok", false}, {"message", "无法启动更新助手，请重新打开简助手后重试。"}};
        process->deleteLater();
        done(response);
    };
    connect(process, &QProcess::readyReadStandardOutput, this, drain);
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, complete);
    connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            complete();
    });
    QTimer::singleShot(0, process, [process] { process->start(); });
}

QFrame *UpdateController::makeUpdateCard()
{
    auto &view = settingsUpdate;
    auto *card = PanelStyle::surfaceCard();
    auto *content = new QVBoxLayout(card);
    content->setContentsMargins(20, 16, 20, 16);
    content->setSpacing(10);

    auto *header = PanelStyle::adaptiveRow(*content, 470, 10);
    auto *version = new QVBoxLayout;
    version->setSpacing(4);
    version->addLayout(PanelStyle::sectionHeading("版本更新", PanelStyle::Glyph::Refresh));
    view.version = label("当前版本 " + qApp->applicationVersion(), "muted");
    view.version->setContentsMargins(28, 0, 0, 0);
    version->addWidget(view.version);
    header->addLayout(version, 1);
    view.check = actionButton("检查更新");
    view.check->setObjectName("updateCheck");
    view.apply = actionButton("下载更新", true);
    auto *actions = new QHBoxLayout;
    actions->addStretch();
    header->addLayout(actions);
    for (auto *button : {view.check, view.apply})
    {
        button->setProperty("updateAction", true);
        actions->addWidget(button);
    }
    view.apply->hide();

    auto *statusPanel = new QFrame;
    statusPanel->setObjectName("updateStatusPanel");
    auto *statusLayout = new QVBoxLayout(statusPanel);
    statusLayout->setContentsMargins(12, 8, 12, 8);
    statusLayout->setSpacing(6);
    auto *feedback = new QHBoxLayout;
    feedback->setSpacing(6);
    view.spinner = PanelStyle::activityIndicator();
    view.spinner->hide();
    view.status = label({}, "updateStatus");
    feedback->addWidget(view.spinner);
    feedback->addWidget(view.status, 1);
    statusLayout->addLayout(feedback);

    view.progressRow = new QWidget;
    auto *progress = new QHBoxLayout(view.progressRow);
    progress->setContentsMargins(0, 0, 0, 0);
    progress->setSpacing(8);
    view.progress = new QProgressBar;
    view.progress->setObjectName("updateProgress");
    view.progress->setAccessibleName("更新下载进度");
    view.progress->setTextVisible(false);
    view.progress->setFixedHeight(6);
    view.percent = label({}, "updatePercent");
    view.percent->setWordWrap(false);
    view.percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    view.percent->setMinimumWidth(view.percent->fontMetrics().horizontalAdvance("100%"));
    progress->addWidget(view.progress, 1);
    progress->addWidget(view.percent);
    statusLayout->addWidget(view.progressRow);
    view.progressRow->hide();
    content->addWidget(statusPanel);

    view.notesSection = new QWidget;
    auto *notes = new QVBoxLayout(view.notesSection);
    notes->setContentsMargins(0, 0, 0, 0);
    notes->setSpacing(4);
    notes->addWidget(label("更新说明", "section"));
    view.notes = label({}, "muted");
    notes->addWidget(view.notes);
    content->addWidget(view.notesSection);
    view.notesSection->hide();
    connect(view.check, &QPushButton::clicked, this, [this] { checkUpdate(); });
    connect(view.apply, &QPushButton::clicked, this, &UpdateController::updateAction);
    return card;
}

void UpdateController::addUpdateSettings(QVBoxLayout *layout, QToolButton &button)
{
    auto *card = makeUpdateCard();
    layout->addWidget(card);
    if (!qEnvironmentVariableIsSet("DESKTOOLS_INSTALLED") || helper().isEmpty())
    {
        settingsUpdate.check->setEnabled(false);
        setUpdateStatus("安装版支持在线更新。");
        return;
    }

    updateButton = &button;
    connect(updateButton, &QToolButton::clicked, this, &UpdateController::updateAction);

    auto *content = static_cast<QVBoxLayout *>(card->layout());
    auto *divider = new QFrame;
    divider->setObjectName("updateDivider");
    divider->setFixedHeight(1);
    content->addWidget(divider);
    auto *preferences = new QHBoxLayout;
    preferences->setSpacing(8);
    auto *automatic = PanelStyle::toggle("自动检查更新");
    automatic->setProperty("deskFocusRing", true);
    automatic->setChecked(settings.value("updates/automatic", true).toBool());
    connect(automatic, &QCheckBox::toggled, this, [this](bool checked) {
        settings.setValue("updates/automatic", checked);
    });
    preferences->addWidget(label("启动时自动检查更新"), 1);
    preferences->addWidget(automatic);
    content->addLayout(preferences);

    const auto lastCheck = settings.value("updates/lastCheck").toDate();
    if (qEnvironmentVariableIsSet("DESKTOOLS_UPDATE_FAILED"))
        setUpdateStatus("更新未完成，已保留上一个可用版本。");
    else if (lastCheck.isValid())
        setUpdateStatus(QStringLiteral("上次检查：%1").arg(QLocale().toString(lastCheck, QLocale::ShortFormat)));
    else
        setUpdateStatus("尚未检查更新。");
    const auto saved = settings.value("updates/available").toStringList();
    if (!qEnvironmentVariableIsSet("DESKTOOLS_UPDATE_FAILED") && saved.value(0) == qApp->applicationVersion())
    {
        updateVersion = saved.value(1);
        updateReady = saved.value(2) == "ready";
        settingsUpdate.apply->setText(updateReady ? QStringLiteral("重启安装") : QStringLiteral("下载更新"));
        refreshUpdateButton();
    }
    else
        settings.remove("updates/available");

    if (automatic->isChecked())
        QTimer::singleShot(4500, this, &UpdateController::checkStartupUpdate);
}

void UpdateController::checkStartupUpdate()
{
    if (!settings.value("updates/automatic", true).toBool())
        return;
    checkUpdate(true);
}

void UpdateController::setUpdateOperation(UpdateOperation operation)
{
    updateOperation = operation;
    updatePercent = -1;
    const bool busy = operation != UpdateOperation::Idle;
    settingsUpdate.check->setEnabled(!busy);
    settingsUpdate.apply->setEnabled(!busy);
    settingsUpdate.spinner->setVisible(operation == UpdateOperation::Checking || operation == UpdateOperation::Downloading);
    settingsUpdate.progressRow->hide();
    refreshUpdateButton();
}

void UpdateController::refreshUpdateButton()
{
    const bool available = !updateVersion.isEmpty();
    settingsUpdate.apply->setVisible(available);
    updateButton->setVisible(available);
    if (!available)
        return;

    using PanelStyle::Glyph;
    QString action = "下载更新";
    QString caption;
    auto glyph = Glyph::Download;
    if (updateOperation == UpdateOperation::Downloading)
    {
        action = "正在下载更新";
        caption = updatePercent < 0 ? QStringLiteral("正在下载…") : QStringLiteral("%1%").arg(updatePercent);
    }
    else if (updateOperation == UpdateOperation::Checking)
    {
        action = "正在检查更新";
        glyph = Glyph::Refresh;
    }
    else if (updateReady)
    {
        action = caption = QStringLiteral("重启安装");
        glyph = Glyph::Refresh;
    }
    else if (!pendingUpdate.value("installer").toString().isEmpty())
        action = "下载新版安装包";

    updateButton->setProperty("deskGlyph", int(glyph));
    updateButton->setIcon(PanelStyle::icon(glyph, false, PanelStyle::tokens().iconInk));
    updateButton->setToolButtonStyle(caption.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    updateButton->setText(caption);
    updateButton->setAccessibleName(action);
    updateButton->setToolTip(QStringLiteral("%1 · 简助手 %2").arg(action, updateVersion));
    updateButton->setEnabled(updateOperation == UpdateOperation::Idle);
}

void UpdateController::checkUpdate(bool automatic, bool resumeAction)
{
    if (!settingsUpdate.check->isEnabled())
        return;
    const auto checkDate = QDate::currentDate();
    const auto previousVersion = updateVersion;
    const bool previousReady = updateReady;
    setUpdateOperation(UpdateOperation::Checking);
    setUpdateStatus("正在检查更新…");
    run({"check"}, [this, automatic, resumeAction, checkDate, previousVersion, previousReady](const QJsonObject &response) {
        setUpdateOperation(UpdateOperation::Idle);
        if (!response.value("ok").toBool())
        {
            const auto error = response.value("message").toString("检查更新失败，请重试。");
            setUpdateStatus(error);
            if (resumeAction)
                notify(error, true);
            return;
        }
        settings.setValue("updates/lastCheck", checkDate);
        showUpdate(response);
        if (automatic && !updateVersion.isEmpty() && updateVersion != previousVersion)
            notify("简助手有可用版本，点击顶部更新图标即可下载。", false);
        if (resumeAction && updateVersion == previousVersion && updateReady == previousReady)
            updateAction();
    });
}

void UpdateController::showUpdate(const QJsonObject &response)
{
    pendingUpdate = response;
    updateVersion = response.value("version").toString();
    updateReady = response.value("ready").toBool();
    const auto &version = updateVersion;
    const bool available = !version.isEmpty();
    if (available)
        settings.setValue("updates/available", QStringList{qApp->applicationVersion(), version, updateReady ? QStringLiteral("ready") : QString{}});
    else
        settings.remove("updates/available");
    refreshUpdateButton();
    const auto notes = available ? response.value("notes").toString().trimmed() : QString{};
    settingsUpdate.notes->setText(notes);
    settingsUpdate.notesSection->setVisible(!notes.isEmpty());
    if (!available)
    {
        setUpdateStatus("当前已是最新版本。");
        return;
    }
    const auto notice = response.value("message").toString();
    auto action = QStringLiteral("下载更新（%1）").arg(sizeLabel(response.value("download").toInteger()));
    if (updateReady)
        action = "重启安装";
    else if (!response.value("installer").toString().isEmpty())
        action = "下载新版安装包";
    settingsUpdate.apply->setText(action);
    if (updateReady)
        setUpdateStatus(QStringLiteral("版本 %1 已准备好，可以重启安装。").arg(version));
    else if (!notice.isEmpty())
        setUpdateStatus(QStringLiteral("可用版本 %1。%2").arg(version, notice));
    else
        setUpdateStatus(QStringLiteral("发现可用版本 %1。").arg(version));
}

void UpdateController::updateAction()
{
    if (!settingsUpdate.check->isEnabled() || updateVersion.isEmpty())
        return;
    if (pendingUpdate.isEmpty())
    {
        checkUpdate(false, true);
        return;
    }
    const auto installer = pendingUpdate.value("installer").toString();
    if (!installer.isEmpty())
    {
        if (!QDesktopServices::openUrl(QUrl(installer)))
            notify("无法打开新版安装包的下载地址。", true);
        return;
    }
    if (updateReady)
    {
        auto question = QStringLiteral("现在重启简助手并安装版本 %1？").arg(updateVersion);
        setUpdateOperation(UpdateOperation::ConfirmingRestart);
        const bool confirmed = PanelStyle::confirm(updateButton->window(), "安装更新", question, "重启安装");
        setUpdateOperation(UpdateOperation::Idle);
        if (!confirmed)
            return;
        const auto error = restart();
        if (!error.isEmpty())
        {
            setUpdateStatus(error);
            notify(error, true);
        }
        return;
    }
    setUpdateOperation(UpdateOperation::Downloading);
    setUpdateStatus("正在下载并校验更新…");
    run({"prepare"}, [this](const QJsonObject &response) {
        setUpdateOperation(UpdateOperation::Idle);
        if (response.value("ok").toBool())
            showUpdate(response);
        else
        {
            const auto error = response.value("message").toString("下载更新失败，请重试。");
            setUpdateStatus(error);
            notify(error, true);
        }
    }, [this](const QJsonObject &progress) {
        const int value = qBound(0, qRound(progress.value("progress").toDouble() * 100), 100);
        if (updatePercent == value)
            return;
        updatePercent = value;
        settingsUpdate.progress->setValue(value);
        settingsUpdate.percent->setText(QStringLiteral("%1%").arg(value));
        settingsUpdate.spinner->hide();
        settingsUpdate.progressRow->show();
        refreshUpdateButton();
    });
}

void UpdateController::setUpdateStatus(const QString &text)
{
    auto *status = settingsUpdate.status;
    if (status->text() == text)
        return;
    status->setText(text);
    if (status->isVisible())
    {
        QAccessibleEvent announcement(status, QAccessible::Alert);
        QAccessible::updateAccessibility(&announcement);
    }
}

void UpdateController::acknowledgeStartup()
{
    const auto path = qEnvironmentVariable("DESKTOOLS_READY_PATH");
    const auto token = qgetenv("DESKTOOLS_READY_TOKEN");
    if (path.isEmpty() || token.isEmpty())
        return;
    QSaveFile marker(path);
    if (marker.open(QIODevice::WriteOnly) && marker.write(token) == token.size())
        marker.commit();
}

bool UpdateController::restartForUpdate()
{
    if (helper().isEmpty())
        return false;
    QProcess process;
    process.setProgram(helper());
    process.setArguments({"apply", QString::number(QCoreApplication::applicationPid())});
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    return process.startDetached();
}
