#include "releasepage.h"
#include "panelstyle.h"
#include <QDesktopServices>
#include <QJsonArray>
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

QString sizeLabel(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
}

void focusProcess(qint64 pid)
{
    EnumWindows([](HWND window, LPARAM value) -> BOOL {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process != DWORD(value) || !IsWindowVisible(window) || GetWindow(window, GW_OWNER))
            return TRUE;
        if (IsIconic(window))
            ShowWindow(window, SW_RESTORE);
        if (!SetForegroundWindow(window))
        {
            FLASHWINFO flash{sizeof(FLASHWINFO), window, FLASHW_TRAY, 2, 0};
            FlashWindowEx(&flash);
        }
        return FALSE;
    }, LPARAM(pid));
}
}

ReleasePage::ReleasePage(QSettings &settings, std::function<bool()> restart,
                         std::function<void(const QString &)> notify, QWidget *parent)
    : QWidget(parent), settings(settings), restart(std::move(restart)), notify(std::move(notify))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 10, 20, 16);
    layout->setSpacing(12);
    layout->addWidget(label("插件中心", "pageTitle"));
    auto *toolbar = new QHBoxLayout;
    filter = PanelStyle::choiceBox();
    filter->setAccessibleName("筛选插件");
    filter->addItems({"全部插件", "已安装"});
    reload = new QPushButton("刷新");
    cancel = new QPushButton("取消下载");
    cancel->hide();
    toolbar->addWidget(filter);
    toolbar->addStretch();
    toolbar->addWidget(cancel);
    toolbar->addWidget(reload);
    layout->addLayout(toolbar);
    pluginStatus = label({});
    pluginProgress = new QProgressBar;
    pluginProgress->setAccessibleName("插件下载进度");
    pluginProgress->hide();
    layout->addWidget(pluginStatus);
    layout->addWidget(pluginProgress);
    pluginScroll = new QScrollArea;
    pluginScroll->setFrameShape(QFrame::NoFrame);
    pluginScroll->setWidgetResizable(true);
    pluginScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(pluginScroll, 1);
    connect(filter, &QComboBox::currentIndexChanged, this, [this] { renderPlugins(); });
    connect(reload, &QPushButton::clicked, this, [this] { refresh(true); });
    connect(cancel, &QPushButton::clicked, this, [this] {
        if (pluginProcess)
        {
            pluginProcess->setProperty("cancelled", true);
            pluginProcess->kill();
        }
    });
    reload->setEnabled(!helper().isEmpty());
}

void ReleasePage::activate()
{
    if (helper().isEmpty())
    {
        message(pluginStatus, "请使用安装版打开插件中心。");
        return;
    }
    if (!pluginProcess)
        refresh(true);
}

QProcess *ReleasePage::run(const QStringList &args, QLabel *status, QProgressBar *progress, Completion done)
{
    auto *process = new QProcess(this);
    process->setProgram(helper());
    process->setArguments(args);
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    auto drain = [process, progress] {
        while (process->canReadLine())
        {
            const auto response = QJsonDocument::fromJson(process->readLine()).object();
            if (response.value("progress").toDouble(-1) >= 0)
            {
                if (progress)
                {
                    progress->show();
                    progress->setValue(qRound(response.value("progress").toDouble() * 100));
                }
            }
            else if (response.contains("ok"))
                process->setProperty("result", response.toVariantMap());
        }
    };
    auto complete = [this, process, status, progress, done = std::move(done), drain]() {
        if (process->property("completed").toBool())
            return;
        process->setProperty("completed", true);
        drain();
        auto response = QJsonObject::fromVariantMap(process->property("result").toMap());
        if (process->property("cancelled").toBool())
            response = {{"ok", false}, {"message", "下载已取消。"}};
        else if (response.isEmpty())
            response = {{"ok", false}, {"message", "无法启动发布助手，请修复或重新安装屏幕工具。"}};
        if (progress)
            progress->hide();
        message(status, response.value("message").toString());
        if (pluginProcess == process)
            pluginProcess = nullptr;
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
    return process;
}

void ReleasePage::setPluginBusy(bool busy, bool canCancel)
{
    reload->setEnabled(!busy);
    cancel->setVisible(busy && canCancel);
    if (pluginBody)
        pluginBody->setEnabled(!busy);
}

void ReleasePage::refresh(bool online)
{
    if (pluginProcess || helper().isEmpty())
        return;
    setPluginBusy(true);
    message(pluginStatus, online ? "正在检查插件目录…" : "正在读取已安装插件…");
    pluginProcess = run({"plugins", qApp->applicationVersion(), online ? "online" : "offline"},
                        pluginStatus, nullptr, [this](const QJsonObject &response) {
        setPluginBusy(false);
        if (response.value("ok").toBool())
        {
            plugins = response.value("plugins").toArray();
            renderPlugins();
        }
    });
}

void ReleasePage::renderPlugins()
{
    if (auto *old = pluginScroll->takeWidget())
        old->deleteLater();
    pluginBody = new QWidget;
    auto *layout = new QVBoxLayout(pluginBody);
    layout->setContentsMargins(0, 0, 5, 0);
    layout->setSpacing(10);
    int shown = 0;
    for (const auto &item : plugins)
    {
        const auto plugin = item.toObject();
        const auto id = plugin.value("id").toString();
        const auto installed = plugin.value("installed").toString();
        const auto available = plugin.value("available").toString();
        const auto required = plugin.value("required").toString();
        if (filter->currentIndex() == 1 && installed.isEmpty())
            continue;
        ++shown;
        auto *card = new QFrame;
        card->setObjectName("card");
        auto *row = new QHBoxLayout(card);
        row->setContentsMargins(14, 10, 12, 10);
        auto *info = new QVBoxLayout;
        info->addWidget(label(plugin.value("name").toString(), "cardName"));
        info->addWidget(label(plugin.value("description").toString()));
        QString details = plugin.value("category").toString();
        if (!installed.isEmpty())
            details += "  ·  已安装 " + installed;
        if (!available.isEmpty())
            details += "  ·  " + available + " / " + sizeLabel(plugin.value("size").toInteger());
        if (!required.isEmpty())
            details += "  ·  适用主程序 " + required;
        info->addWidget(label(details, "muted"));
        row->addLayout(info, 1);
        if (plugin.value("canOpen").toBool())
        {
            auto *open = new QPushButton("打开");
            connect(open, &QPushButton::clicked, this, [this, id] { pluginAction("plugin-open", id); });
            row->addWidget(open);
        }
        if (!available.isEmpty())
        {
            const auto action = installed.isEmpty() ? QString("下载") :
                (plugin.value("rollback").toBool() ? QString("回退") : QString("更新"));
            auto *download = new QPushButton(action);
            connect(download, &QPushButton::clicked, this, [this, id, available] { pluginAction("plugin-install", id, {available}); });
            row->addWidget(download);
        }
        if (!installed.isEmpty())
        {
            auto *remove = new QPushButton("卸载");
            connect(remove, &QPushButton::clicked, this, [this, id] {
                QMessageBox box(QMessageBox::Question, "卸载插件", "卸载所选插件？", QMessageBox::Yes | QMessageBox::Cancel, this);
                auto *clear = new QCheckBox("同时删除该插件的设置和数据");
                box.setCheckBox(clear);
                box.setDefaultButton(QMessageBox::Cancel);
                if (box.exec() == QMessageBox::Yes)
                    pluginAction("plugin-uninstall", id, {clear->isChecked() ? "remove" : "keep"});
            });
            row->addWidget(remove);
        }
        layout->addWidget(card);
    }
    if (!shown)
        layout->addWidget(label(filter->currentIndex() == 1 ? "暂无已安装插件。" : "当前没有可显示的插件。"));
    layout->addStretch();
    pluginScroll->setWidget(pluginBody);
    pluginBody->setEnabled(!pluginProcess);
}

void ReleasePage::pluginAction(const QString &command, const QString &id, const QStringList &extra)
{
    if (pluginProcess)
        return;
    if (auto *existing = openProcesses.value(id))
    {
        if (command == "plugin-open")
            focusProcess(existing->processId());
        else
            message(pluginStatus, "请先关闭插件窗口。");
        return;
    }
    const bool install = command == "plugin-install";
    setPluginBusy(true, install);
    message(pluginStatus, install ? "正在下载并校验插件…" : "正在处理插件…");
    if (install)
    {
        pluginProgress->setValue(0);
        pluginProgress->show();
    }
    pluginProcess = run(QStringList{command, qApp->applicationVersion(), id} + extra,
                        pluginStatus, install ? pluginProgress : nullptr, [this, command, id](const QJsonObject &response) {
        setPluginBusy(false);
        if (!response.value("ok").toBool())
            return;
        if (command == "plugin-open")
            openPlugin(id, response);
        else
            refresh(true);
    });
}

void ReleasePage::openPlugin(const QString &id, const QJsonObject &response)
{
    const auto program = response.value("program").toString();
    auto *process = new QProcess(qApp);
    openProcesses.insert(id, process);
    process->setProgram(program);
    process->setArguments({"--data-dir", response.value("dataDir").toString(), "--theme",
                           PanelStyle::darkTheme() ? "dark" : "light"});
    process->setWorkingDirectory(QFileInfo(program).absolutePath());
    connect(process, &QProcess::errorOccurred, this, [this, id, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
        {
            openProcesses.remove(id);
            message(pluginStatus, "无法启动插件。");
            process->deleteLater();
        }
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, id, process](int code, QProcess::ExitStatus result) {
        openProcesses.remove(id);
        if (result != QProcess::NormalExit || code != 0)
            message(pluginStatus, "插件异常退出。");
        process->deleteLater();
    });
    process->start();
}

void ReleasePage::addAbout(QVBoxLayout *layout)
{
    auto *card = new QFrame;
    card->setObjectName("card");
    auto *content = new QVBoxLayout(card);
    content->addWidget(label("关于", "section"));
    content->addWidget(label("当前版本 " + qApp->applicationVersion()));
    auto *automatic = PanelStyle::toggle("自动检查更新");
    automatic->setChecked(settings.value("updates/automatic", true).toBool());
    connect(automatic, &QCheckBox::toggled, this, [this](bool checked) { settings.setValue("updates/automatic", checked); });
    content->addWidget(automatic);
    updateDescription = label({});
    updateStatus = label({});
    updateProgress = new QProgressBar;
    updateProgress->hide();
    updateProgress->setAccessibleName("更新下载进度");
    content->addWidget(updateDescription);
    content->addWidget(updateStatus);
    content->addWidget(updateProgress);
    auto *buttons = new QHBoxLayout;
    checkButton = new QPushButton("检查更新");
    applyButton = new QPushButton("下载更新");
    applyButton->hide();
    buttons->addWidget(checkButton);
    buttons->addWidget(applyButton);
    buttons->addStretch();
    content->addLayout(buttons);
    layout->addWidget(card);
    connect(checkButton, &QPushButton::clicked, this, [this] { checkUpdate(); });
    connect(applyButton, &QPushButton::clicked, this, [this] { updateAction(); });
    if (helper().isEmpty())
    {
        checkButton->setEnabled(false);
        automatic->setEnabled(false);
        message(updateStatus, "安装版支持在线更新。");
        return;
    }
    if (qEnvironmentVariableIsSet("DESKTOOLS_UPDATE_FAILED"))
        message(updateStatus, "更新未完成，已保留上一个可用版本。");
    QTimer::singleShot(4500, this, [this] {
        if (settings.value("updates/automatic", true).toBool() &&
            settings.value("updates/lastCheck").toDate() != QDate::currentDate())
            checkUpdate(true);
    });
}

void ReleasePage::checkUpdate(bool automatic)
{
    if (!checkButton->isEnabled())
        return;
    checkButton->setEnabled(false);
    applyButton->setEnabled(false);
    if (!automatic)
        message(updateStatus, "正在检查更新…");
    run({"check"}, updateStatus, nullptr, [this, automatic](const QJsonObject &response) {
        checkButton->setEnabled(true);
        applyButton->setEnabled(true);
        if (!response.value("ok").toBool())
            return;
        settings.setValue("updates/lastCheck", QDate::currentDate());
        showUpdate(response);
        if (automatic && !response.value("version").toString().isEmpty())
            notify("屏幕工具有新版本，可在「设置 → 关于」中查看。");
    });
}

void ReleasePage::showUpdate(const QJsonObject &response)
{
    pendingUpdate = response;
    const auto version = response.value("version").toString();
    const bool available = !version.isEmpty();
    applyButton->setVisible(available);
    if (!available)
    {
        updateDescription->clear();
        message(updateStatus, "当前已是最新版本。");
        return;
    }
    auto text = "可用版本 " + version;
    const auto notes = response.value("notes").toString();
    if (!notes.isEmpty())
        text += "\n" + notes;
    QStringList unavailable;
    for (const auto &item : response.value("incompatible").toArray())
        unavailable.append(item.toString());
    if (!unavailable.isEmpty())
        text += "\n更新后暂不可用的插件  " + unavailable.join("、");
    updateDescription->setText(text);
    if (!response.value("installer").toString().isEmpty())
        applyButton->setText("下载新版安装包");
    else if (response.value("ready").toBool())
        applyButton->setText("重启并安装");
    else
        applyButton->setText("下载更新（" + sizeLabel(response.value("download").toInteger()) + "）");
}

void ReleasePage::updateAction()
{
    const auto installer = pendingUpdate.value("installer").toString();
    if (!installer.isEmpty())
    {
        QDesktopServices::openUrl(QUrl(installer));
        return;
    }
    if (pendingUpdate.value("ready").toBool())
    {
        if (QMessageBox::question(this, "安装更新", "现在重启屏幕工具并安装更新？") == QMessageBox::Yes && !restart())
            message(updateStatus, "请完成当前截图、录制或关闭插件窗口后，再试一次。");
        return;
    }
    checkButton->setEnabled(false);
    applyButton->setEnabled(false);
    updateProgress->setValue(0);
    updateProgress->show();
    message(updateStatus, "正在下载并校验更新…");
    run({"prepare"}, updateStatus, updateProgress, [this](const QJsonObject &response) {
        checkButton->setEnabled(true);
        applyButton->setEnabled(true);
        if (response.value("ok").toBool())
        {
            showUpdate(response);
            if (response.value("ready").toBool())
                message(updateStatus, "更新已准备好，可以重启安装。");
        }
    });
}

void ReleasePage::message(QLabel *target, const QString &text)
{
    target->setText(text);
    target->setVisible(!text.isEmpty());
}

void ReleasePage::acknowledgeStartup()
{
    const auto path = qEnvironmentVariable("DESKTOOLS_READY_PATH");
    const auto token = qgetenv("DESKTOOLS_READY_TOKEN");
    if (path.isEmpty() || token.isEmpty())
        return;
    QSaveFile marker(path);
    if (marker.open(QIODevice::WriteOnly) && marker.write(token) == token.size())
        marker.commit();
}

bool ReleasePage::restartForUpdate()
{
    if (helper().isEmpty())
        return false;
    QProcess process;
    process.setProgram(helper());
    process.setArguments({"apply", QString::number(QCoreApplication::applicationPid())});
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    return process.startDetached();
}
