#include "networkpage.h"
#include "panelstyle.h"
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>
#include <algorithm>
#include <memory>

namespace
{
QString systemFile(const QString &name)
{
    wchar_t path[MAX_PATH];
    const auto count = GetSystemDirectoryW(path, MAX_PATH);
    return count && count < MAX_PATH ? QString::fromWCharArray(path, count) + "/" + name : QString();
}
QString shell()
{
    return systemFile("WindowsPowerShell/v1.0/powershell.exe");
}
QString encode(const QString &script)
{
    return QString::fromLatin1(
        QByteArray(reinterpret_cast<const char *>(script.utf16()), script.size() * 2).toBase64());
}
QString encodedScript(const QString &name, QJsonObject request)
{
    QFile file(":/network/" + name);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto json = QJsonDocument(request).toJson(QJsonDocument::Compact).toBase64();
    return encode("$env:PSModulePath=$PSHOME+'\\Modules';$ProgressPreference='SilentlyContinue';"
                  "$request=ConvertFrom-Json ([Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('" +
                  QString::fromLatin1(json) + "')))\n" + QString::fromUtf8(file.readAll()));
}
QStringList shellArgs(const QString &encoded)
{
    return {"-NoLogo", "-NoProfile", "-NonInteractive", "-EncodedCommand", encoded};
}
QStringList manualDns(QString guid)
{
    QSettings key("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\" + guid,
                  QSettings::NativeFormat);
    return key.value("NameServer").toString().split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
}
QLabel *label(QString text, const char *role)
{
    auto *w = new QLabel(text);
    w->setTextFormat(Qt::PlainText);
    w->setWordWrap(true);
    w->setObjectName(role);
    return w;
}
QPushButton *button(QString text, bool primary = false)
{
    auto *b = new QPushButton(text);
    if (primary)
        b->setObjectName("accent");
    b->setCursor(Qt::PointingHandCursor);
    b->setMinimumHeight(32);
    return b;
}
QVBoxLayout *card(QBoxLayout *layout, int stretch = 0)
{
    auto *frame = PanelStyle::surfaceCard();
    layout->addWidget(frame, stretch);
    auto *box = new QVBoxLayout(frame);
    box->setContentsMargins(16, 12, 16, 12);
    box->setSpacing(8);
    return box;
}
QString backupKey(const QString &guid)
{
    return "network/originalIPv4/" + guid;
}

class NetworkTabs final : public QTabBar
{
  protected:
    void paintEvent(QPaintEvent *event) override
    {
        QTabBar::paintEvent(event);
        if (!hasFocus() || !window()->testAttribute(Qt::WA_KeyboardFocusChange) || currentIndex() < 0)
            return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(PanelStyle::darkTheme() ? QColor(Qt::white) : palette().color(QPalette::WindowText),
                            1, Qt::DotLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(tabRect(currentIndex()).adjusted(2, 2, -2, -4), 4, 4);
    }
};
} // namespace

NetworkPage::NetworkPage(QWidget *parent) : QScrollArea(parent)
{
    setAccessibleName("网络");
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    setWidget(body);
    body->setAutoFillBackground(false);
    viewport()->setAutoFillBackground(false);
    auto *layout = new QVBoxLayout(body);
    // The stack clips its children. Keep the shadow gutter inside each view.
    const auto shadow = PanelStyle::cardShadowMargins;
    layout->setContentsMargins(20 - shadow.left(), 6, 20 - shadow.right(), 16 - shadow.bottom());
    layout->setSpacing(2);
    auto *heading = new QHBoxLayout;
    heading->setContentsMargins(shadow.left(), 0, shadow.right(), 0);
    heading->addWidget(label("网络", "featureName"));
    heading->addStretch();
    auto *tabs = new NetworkTabs;
    tabs->setObjectName("networkTabs");
    tabs->setAccessibleName("网络工具");
    tabs->setExpanding(false);
    tabs->setDrawBase(false);
    tabs->setFocusPolicy(Qt::StrongFocus);
    auto *pages = new QStackedWidget;
    for (const QString &title : {"网络修复", "DNS 选优"})
    {
        tabs->addTab(title);
        auto *view = new QWidget;
        const auto policy = pages->count() ? QSizePolicy::Ignored : QSizePolicy::Preferred;
        view->setSizePolicy(policy, policy);
        pages->addWidget(view);
    }
    heading->addWidget(tabs);
    layout->addLayout(heading);

    auto *adapterBar = new QWidget;
    auto *adapters = new QHBoxLayout(adapterBar);
    adapters->setContentsMargins(shadow.left(), 8, shadow.right(), 0);
    adapters->setSpacing(8);
    auto *adapterLabel = label("目标网卡", "section");
    adapters->addWidget(adapterLabel);
    interfaces = PanelStyle::choiceBox();
    interfaces->setAccessibleName("目标网卡");
    adapterLabel->setBuddy(interfaces);
    adapters->addWidget(interfaces, 1);
    refresh = button("刷新");
    adapters->addWidget(refresh);
    layout->addWidget(adapterBar);
    layout->addWidget(pages, 1);
    auto content = [&](int id) {
        auto *box = new QVBoxLayout(pages->widget(id));
        box->setContentsMargins(shadow);
        box->setSpacing(12);
        return box;
    };
    auto cardHeading = [](QVBoxLayout *box, QString title, QPushButton *action) {
        auto *line = new QHBoxLayout;
        line->addWidget(label(title, "section"), 1);
        line->addWidget(action);
        box->addLayout(line);
    };

    auto *repair = content(0);
    auto *inspection = card(repair, 1);
    diagnose = button("开始诊断", true);
    cardHeading(inspection, "连接诊断", diagnose);
    auto *checks = new QGridLayout;
    checks->setHorizontalSpacing(20);
    checks->setVerticalSpacing(8);
    int index = 0;
    for (const QString &name : {"网卡链路", "IPv4 地址", "默认网关", "DNS 解析", "Windows 联网探测", "系统 HTTPS 连接"})
    {
        auto *cell = new QVBoxLayout;
        cell->setSpacing(2);
        cell->addWidget(label(name, "metricDetail"));
        auto *value = label("待检测", "section");
        value->setAccessibleName(name);
        cell->addWidget(value);
        checkValues.insert(name, value);
        checks->addLayout(cell, index / 2, index % 2);
        ++index;
    }
    checks->setColumnStretch(0, 1);
    checks->setColumnStretch(1, 1);
    inspection->addLayout(checks, 1);
    repairStatus = label("准备诊断", "muted");
    inspection->addWidget(repairStatus);
    auto *repairs = card(repair);
    auto *actions = new QHBoxLayout;
    actions->addWidget(label("修复操作", "section"), 1);
    flush = button("清除 DNS 缓存");
    renew = button("续租 DHCP");
    actions->addWidget(flush);
    actions->addWidget(renew);
    repairs->addLayout(actions);

    auto *dns = content(1);
    auto *results = card(dns, 1);
    rank = button("开始评测", true);
    cardHeading(results, "DNS 服务器排名", rank);
    ranking = new QTableWidget(0, 4);
    ranking->setAccessibleName("DNS 服务器排名，选择一行可应用到目标网卡");
    ranking->setObjectName("dnsResults");
    ranking->setHorizontalHeaderLabels({"解析服务", "IPv4 地址", "成功次数", "中位耗时"});
    ranking->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ranking->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    ranking->horizontalHeader()->setSectionsClickable(false);
    ranking->horizontalHeader()->setHighlightSections(false);
    ranking->verticalHeader()->hide();
    ranking->verticalHeader()->setDefaultSectionSize(28);
    ranking->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ranking->setSelectionBehavior(QAbstractItemView::SelectRows);
    ranking->setSelectionMode(QAbstractItemView::SingleSelection);
    ranking->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ranking->setShowGrid(false);
    ranking->setFrameShape(QFrame::NoFrame);
    results->addWidget(ranking, 1);
    dnsStatus = label("按查询成功次数、解析耗时排序", "metricDetail");
    results->addWidget(dnsStatus);
    auto *config = card(dns);
    auto *dnsActions = new QHBoxLayout;
    dnsActions->addWidget(label("IPv4 DNS 配置", "section"), 1);
    apply = button("应用所选 DNS");
    restore = button("恢复原配置");
    dnsActions->addWidget(apply);
    dnsActions->addWidget(restore);
    config->addLayout(dnsActions);
    connect(ranking, &QTableWidget::itemSelectionChanged, this, &NetworkPage::syncActions);
    connect(tabs, &QTabBar::currentChanged, this, [this, pages](int id) {
        pages->currentWidget()->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        pages->setCurrentIndex(id);
        pages->currentWidget()->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        verticalScrollBar()->setValue(0);
    });
    connect(refresh, &QPushButton::clicked, this, &NetworkPage::loadAdapters);
    connect(interfaces, &QComboBox::currentIndexChanged, this, [this] {
        rankingComplete = false;
        displayRanking({});
        for (auto *value : checkValues)
            value->setText("待检测");
        repairStatus->setText("准备诊断");
        auto list = adapter().value("dns").toArray().toVariantList();
        QStringList addresses;
        for (const auto &v : list)
            addresses << v.toString();
        dnsStatus->setText("当前 IPv4 DNS · " + (addresses.isEmpty() ? QString("无") : addresses.join("、")));
        syncActions();
    });
    connect(diagnose, &QPushButton::clicked, this, [this] {
        if (job)
            stopJob();
        else
            diagnoseAdapter();
    });
    connect(rank, &QPushButton::clicked, this, [this] {
        if (job)
            stopJob();
        else
            rankDns();
    });
    connect(apply, &QPushButton::clicked, this, [this] { change("apply"); });
    connect(restore, &QPushButton::clicked, this, [this] { change("restore"); });
    connect(flush, &QPushButton::clicked, this, [this] { change("flush"); });
    connect(renew, &QPushButton::clicked, this, [this] { change("renew"); });
    syncActions();
}

NetworkPage::~NetworkPage()
{
    if (job)
    {
        job->disconnect(this);
        job->kill();
        job->waitForFinished(1000);
    }
}

void NetworkPage::showEvent(QShowEvent *event)
{
    QScrollArea::showEvent(event);
    if (!job && !interfaces->count())
        loadAdapters();
}

QJsonObject NetworkPage::adapter() const
{
    return interfaces->currentData().toJsonObject();
}

void NetworkPage::loadAdapters()
{
    auto previous = adapter().value("guid").toString();
    interfaces->clear();
    ULONG size = 16384;
    QByteArray buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int n = 0; n < 3 && rc == ERROR_BUFFER_OVERFLOW; ++n)
    {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()), &size);
    }
    int selected = -1;
    DWORD best = 0;
    GetBestInterface(inet_addr("1.1.1.1"), &best);
    if (rc == NO_ERROR)
    {
        for (auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()); a; a = a->Next)
        {
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->OperStatus != IfOperStatusUp)
                continue;
            QUuid id(QString::fromLatin1(a->AdapterName));
            if (id.isNull())
                continue;
            QJsonArray dns;
            for (auto *s = a->FirstDnsServerAddress; s; s = s->Next)
            {
                if (!s->Address.lpSockaddr || s->Address.lpSockaddr->sa_family != AF_INET)
                    continue;
                char address[INET_ADDRSTRLEN];
                auto *v4 = reinterpret_cast<sockaddr_in *>(s->Address.lpSockaddr);
                if (InetNtopA(AF_INET, &v4->sin_addr, address, sizeof(address)))
                    dns.append(QString::fromLatin1(address));
            }
            auto guid = id.toString();
            QJsonObject data{{"guid", guid}, {"dns", dns}, {"dhcp", bool(a->Dhcpv4Enabled)}};
            if (guid == previous || (a->IfIndex == best && selected < 0))
                selected = interfaces->count();
            interfaces->addItem(QString::fromWCharArray(a->FriendlyName), data);
        }
    }
    if (selected >= 0)
        interfaces->setCurrentIndex(selected);
    if (!interfaces->count())
    {
        repairStatus->setText("未找到已连接的 IPv4 网卡。连接网络后可刷新。");
        dnsStatus->setText(repairStatus->text());
    }
    syncActions();
}

void NetworkPage::syncActions()
{
    const bool idle = !job && !changeInProgress;
    const bool connected = !adapter().isEmpty();
    interfaces->setEnabled(idle);
    refresh->setEnabled(idle);
    diagnose->setEnabled((idle && connected) || diagnose->text() == "取消诊断");
    rank->setEnabled((idle && connected) || rank->text() == "取消评测");
    apply->setEnabled(idle && connected && rankingComplete && !selectedServer().isEmpty());
    restore->setEnabled(idle && connected && QSettings().contains(backupKey(adapter()["guid"].toString())));
    flush->setEnabled(idle);
    renew->setEnabled(idle && adapter()["dhcp"].toBool());
}

void NetworkPage::stopJob()
{
    if (job && !changeInProgress)
    {
        job->setProperty("stopReason", "已取消");
        job->kill();
    }
}

void NetworkPage::run(QString program, QStringList arguments, int timeout,
                      std::function<void(QByteArray)> output, std::function<void(int, QString)> done)
{
    auto *p = new QProcess(this);
    job = p;
    syncActions();
    p->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    connect(p, &QProcess::readyReadStandardOutput, this, [p, output] { output(p->readAllStandardOutput()); });
    auto finish = [this, p, output, done](int code, QString error) {
        if (job != p)
            return;
        auto remaining = p->readAllStandardOutput();
        if (!remaining.isEmpty())
            output(remaining);
        auto reason = p->property("stopReason").toString();
        job = nullptr;
        p->deleteLater();
        done(code, reason.isEmpty() ? error : reason);
        syncActions();
    };
    connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            finish(-1, "无法启动 Windows 网络组件");
    });
    connect(p, &QProcess::finished, this, [p, finish](int code, QProcess::ExitStatus state) {
        QString error = code ? QString::fromUtf8(p->readAllStandardError()).trimmed().left(220) : QString();
        finish(state == QProcess::NormalExit ? code : -1, error);
    });
    if (timeout > 0)
        QTimer::singleShot(timeout, p, [p] {
            if (p->state() != QProcess::NotRunning)
            {
                p->setProperty("stopReason", "操作超时");
                p->kill();
            }
        });
    p->setStandardInputFile(QProcess::nullDevice());
    p->start(program, arguments);
}

void NetworkPage::probe(QJsonObject request, std::function<void(QJsonObject)> output,
                        std::function<void(int, QString)> done)
{
    auto pending = std::make_shared<QByteArray>();
    auto failure = std::make_shared<QString>();
    run(
        shell(), shellArgs(encodedScript("networkprobe.ps1", request)), request["op"] == "rank" ? 150000 : 35000,
        [pending, failure, output](QByteArray data) {
            pending->append(data);
            qsizetype end;
            while ((end = pending->indexOf('\n')) >= 0)
            {
                auto item = QJsonDocument::fromJson(pending->left(end).trimmed()).object();
                pending->remove(0, end + 1);
                if (item.contains("error"))
                    *failure = item["error"].toString();
                else if (!item.isEmpty())
                    output(item);
            }
        },
        [failure, done](int code, QString error) {
            if (!failure->isEmpty())
                error = *failure;
            if (code && error.isEmpty())
                error = "Windows 检测失败";
            done(code, error);
        });
}

void NetworkPage::diagnoseAdapter()
{
    diagnose->setText("取消诊断");
    repairStatus->setText("正在分项检查…");
    for (auto *value : checkValues)
        value->setText("待检测");
    probe(
        {{"op", "diagnose"}, {"guid", adapter()["guid"]}},
        [this](QJsonObject v) {
            if (auto *value = checkValues.value(v["label"].toString()))
                value->setText(v["value"].toString().simplified());
        },
        [this](int code, QString error) {
            repairStatus->setText(code || !error.isEmpty() ? error : "诊断完成，可按需选择修复操作。");
            diagnose->setText("重新诊断");
        });
}

QStringList NetworkPage::candidateServers() const
{
    QStringList servers;
    for (const auto &v : adapter()["dns"].toArray())
        servers << v.toString();
    servers << "223.5.5.5" << "119.29.29.29" << "1.1.1.1";
    servers.removeDuplicates();
    return servers;
}

QString NetworkPage::selectedServer() const
{
    auto *item = ranking->item(ranking->currentRow(), 1);
    return item && item->isSelected() && item->flags().testFlag(Qt::ItemIsSelectable) ? item->text() : QString();
}

void NetworkPage::displayRanking(const QList<QJsonObject> &rows)
{
    QSignalBlocker block(ranking);
    auto pending = candidateServers();
    QList<QJsonObject> shown = rows;
    for (const auto &r : rows)
        pending.removeAll(r["server"].toString());
    for (const auto &ip : pending)
        shown.append(QJsonObject{{"server", ip}});
    static const QHash<QString, QString> providers{
        {"223.5.5.5", "阿里 DNS"}, {"119.29.29.29", "DNSPod"}, {"1.1.1.1", "Cloudflare"}};
    ranking->clearContents();
    ranking->setRowCount(shown.size());
    for (int i = 0; i < shown.size(); ++i)
    {
        const auto &r = shown[i];
        QString ip = r["server"].toString();
        int passed = r["passed"].toInt();
        QString name = providers.value(ip, "网卡 DNS");
        QStringList cells{name, ip, r.contains("passed") ? QString("%1 / 3").arg(passed) : "—",
                          passed                 ? QString::number(r["ms"].toDouble(), 'f', 1) + " ms"
                          : r.contains("passed") ? QString("未解析")
                                                 : QString("—")};
        for (int c = 0; c < cells.size(); ++c)
        {
            auto *item = new QTableWidgetItem(cells[c]);
            item->setFlags(rankingComplete && passed ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::ItemIsEnabled);
            ranking->setItem(i, c, item);
        }
    }
    ranking->setMinimumHeight(ranking->horizontalHeader()->sizeHint().height() +
                              qMin(ranking->rowCount(), 5) * ranking->verticalHeader()->defaultSectionSize() + 4);
    if (rankingComplete && !rows.isEmpty() && rows.first()["passed"].toInt())
        ranking->setCurrentCell(0, 0, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void NetworkPage::rankDns()
{
    const auto servers = candidateServers();
    rank->setText("取消评测");
    rankingComplete = false;
    displayRanking({});
    dnsStatus->setText("正在比较候选服务器，每台查询三个域名…");
    auto rows = std::make_shared<QList<QJsonObject>>();
    probe(
        {{"op", "rank"}, {"servers", QJsonArray::fromStringList(servers)}},
        [this, rows](QJsonObject v) {
            rows->append(v);
            std::stable_sort(rows->begin(), rows->end(), [](const QJsonObject &a, const QJsonObject &b) {
                if (a["passed"].toInt() != b["passed"].toInt())
                    return a["passed"].toInt() > b["passed"].toInt();
                return a["ms"].toDouble() < b["ms"].toDouble();
            });
            displayRanking(*rows);
        },
        [this, rows](int code, QString error) {
            rank->setText("重新评测");
            if (code || !error.isEmpty())
            {
                dnsStatus->setText(error);
                return;
            }
            rankingComplete = true;
            displayRanking(*rows);
            dnsStatus->setText(!selectedServer().isEmpty() ? "已选中本次首选服务器，可选择其他成功的行。"
                                                           : "没有候选服务器成功返回 A 记录。");
        });
}

void NetworkPage::change(QString op)
{
    if (job || changeInProgress)
        return;
    const QString guid = adapter()["guid"].toString();
    const bool dnsChange = op == "apply" || op == "restore";
    auto *status = dnsChange ? dnsStatus : repairStatus;
    QString key = backupKey(guid);
    QSettings settings;
    QStringList expected = manualDns(guid);
    QStringList target;
    QString prompt;
    if (op == "apply")
    {
        const auto server = selectedServer();
        if (!rankingComplete || server.isEmpty())
            return;
        target << server;
        if (target == expected)
        {
            status->setText("所选 DNS 已在使用。");
            return;
        }
        prompt = "将 %1 的 IPv4 DNS 设为 %2？原配置将被保存。";
        prompt = prompt.arg(interfaces->currentText(), target.first());
    }
    else if (op == "restore")
    {
        if (!settings.contains(key))
            return;
        target = settings.value(key).toStringList();
        prompt = QString("将 %1 的 IPv4 DNS 恢复为 %2？")
                     .arg(interfaces->currentText(), target.isEmpty() ? "自动获取" : target.join("、"));
    }
    else if (op == "renew")
    {
        prompt = "为 " + interfaces->currentText() + " 续租 DHCP 地址？网络连接可能短暂中断。";
    }
    else
    {
        prompt = "清除这台电脑的 DNS 解析缓存？";
    }
    QMessageBox confirmation(QMessageBox::Question, "确认网络更改", prompt, QMessageBox::NoButton, this);
    const QString action = op == "apply" ? "应用 DNS" : op == "restore" ? "恢复配置" :
                           op == "renew" ? "续租地址" : "清除缓存";
    auto *confirm = confirmation.addButton(action, QMessageBox::AcceptRole);
    auto *cancel = confirmation.addButton("取消", QMessageBox::RejectRole);
    confirmation.setDefaultButton(cancel);
    confirmation.setEscapeButton(cancel);
    confirmation.exec();
    if (confirmation.clickedButton() != confirm)
        return;
    // Persist before elevation so an interrupted application can still offer recovery.
    const bool firstApply = op == "apply" && !settings.contains(key);
    if (firstApply)
    {
        settings.setValue(key, expected);
        settings.sync();
        if (settings.status() != QSettings::NoError)
        {
            status->setText("无法保存原 DNS 配置。");
            return;
        }
    }
    QJsonObject request{{"op", dnsChange ? "dns" : op},
                        {"guid", guid},
                        {"expected", QJsonArray::fromStringList(expected)},
                        {"servers", QJsonArray::fromStringList(target)}};
    QString encoded = encodedScript("networkchange.ps1", request);
    // Elevate the Windows system interpreter. Only compiled-in operations and JSON data are passed.
    QString wrapper =
        QStringLiteral(
            "$env:PSModulePath=$PSHOME+'\\Modules'; try { $p=Start-Process (Join-Path $PSHOME powershell.exe) "
            "-ArgumentList '-NoLogo -NoProfile -NonInteractive -EncodedCommand %1' -Verb RunAs -WindowStyle Hidden "
            "-PassThru -Wait -ErrorAction Stop; exit $p.ExitCode } catch { exit 7 }")
            .arg(encoded);
    status->setText("等待 Windows 授权并执行…");
    changeInProgress = true;
    run(
        shell(), shellArgs(encode(wrapper)), 0, [](QByteArray) {},
        [this, op, status, key, dnsChange, target, guid, expected, firstApply](int code, QString error) {
            changeInProgress = false;
            if (code || !error.isEmpty())
            {
                if (firstApply && manualDns(guid) == expected)
                    QSettings().remove(key);
                if (code == 7)
                    error = "未获得 Windows 管理员授权";
                else if (code == 4)
                    error = "网卡配置已变化，请刷新后重试";
                else if (code == 6)
                    error = "系统未确认新配置，可恢复原配置";
                else if (error.isEmpty())
                    error = "操作失败，请检查网卡状态或系统策略";
                status->setText(error);
                return;
            }
            if (dnsChange && manualDns(guid) != target)
            {
                status->setText("配置读取结果与目标不符，可恢复原配置。");
                return;
            }
            if (op == "restore")
                QSettings().remove(key);
            loadAdapters();
            if (dnsChange)
                status->setText(op == "restore" ? "已恢复原 IPv4 DNS 配置。"
                                                : "已应用 IPv4 DNS · " + target.join("、"));
            else if (!adapter().isEmpty())
                diagnoseAdapter();
            else
                status->setText("操作已完成，请刷新并检查网卡状态。");
        });
}
