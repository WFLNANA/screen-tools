#include "networkpage.h"
#include "panelstyle.h"
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>
#include <algorithm>
#include <memory>

namespace {
QString systemFile(const QString &name)
{
    wchar_t path[MAX_PATH];
    const auto count = GetSystemDirectoryW(path, MAX_PATH);
    return count && count < MAX_PATH ? QString::fromWCharArray(path, count) + "/" + name : QString();
}
QString shell() { return systemFile("WindowsPowerShell/v1.0/powershell.exe"); }
QString encode(const QString &script)
{
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(script.utf16()), script.size()*2).toBase64());
}
QString encodedScript(const QString &name, QJsonObject request)
{
    QFile file(":/network/" + name);
    if (!file.open(QIODevice::ReadOnly)) return {};
    auto json = QJsonDocument(request).toJson(QJsonDocument::Compact).toBase64();
    return encode("$env:PSModulePath=$PSHOME+'\\Modules';$ProgressPreference='SilentlyContinue';"
                  "$request=ConvertFrom-Json ([Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('" +
                  QString::fromLatin1(json) + "')))\n" + QString::fromUtf8(file.readAll()));
}
QStringList shellArgs(const QString &encoded)
{
    return {"-NoLogo","-NoProfile","-NonInteractive","-EncodedCommand",encoded};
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
    if (primary) b->setObjectName("accent");
    b->setCursor(Qt::PointingHandCursor);
    b->setMinimumHeight(32);
    return b;
}
QVBoxLayout *card(QVBoxLayout *layout)
{
    auto *frame = PanelStyle::surfaceCard();
    layout->addWidget(frame, 1);
    auto *box = new QVBoxLayout(frame);
    box->setContentsMargins(20,16,20,16);
    box->setSpacing(10);
    return box;
}
QString backupKey(const QString &guid) { return "network/originalIPv4/" + guid; }
}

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
    layout->setContentsMargins(20,6,20,16);
    layout->setSpacing(12);
    auto *tabs = new QHBoxLayout;
    auto *group = new QButtonGroup(this);
    pages = new QStackedWidget;
    for (const QString &title : {"网络测速","网络修复","DNS 选优"}) {
        auto *b = button(title);
        b->setCheckable(true);
        group->addButton(b, pages->count());
        tabs->addWidget(b);
        pages->addWidget(new QWidget);
        if (pages->count() == 1) b->setChecked(true);
    }
    layout->addLayout(tabs);
    adapterBar = new QWidget;
    auto *adapters = new QHBoxLayout(adapterBar);
    adapters->setContentsMargins(0,0,0,0);
    adapters->addWidget(label("目标网卡","section"));
    interfaces = PanelStyle::choiceBox();
    interfaces->setAccessibleName("目标网卡");
    adapters->addWidget(interfaces,1);
    refresh = button("刷新");
    adapters->addWidget(refresh);
    layout->addWidget(adapterBar);
    adapterBar->hide();
    layout->addWidget(pages,1);
    auto content = [&](int id) {
        auto *box = new QVBoxLayout(pages->widget(id));
        box->setContentsMargins(0,0,0,0);
        return card(box);
    };
    auto *speed = content(0);
    speed->addWidget(label("Cloudflare 边缘网络","featureName"));
    speed->addWidget(label("单连接 HTTPS 测速 · 单次上下行测试数据合计最多 21 MiB","muted"));
    auto *metrics = new QHBoxLayout;
    auto metric = [&](QString name) {
        auto *box = new QVBoxLayout;
        box->addWidget(label(name,"section"));
        auto *value = label("—","metricValue");
        box->addWidget(value);
        box->addWidget(label("Mbps","metricDetail"));
        metrics->addLayout(box,1);
        return value;
    };
    download = metric("下载"); upload = metric("上传");
    speed->addStretch(); speed->addLayout(metrics); speed->addStretch();
    speedStatus = label("准备就绪","muted");
    speed->addWidget(speedStatus);
    speedButton = button("开始测速",true);
    speed->addWidget(speedButton,0,Qt::AlignLeft);

    auto *repair = content(1);
    repair->addWidget(label("连接诊断","featureName"));
    diagnostics = label("检查网卡、IPv4 地址、默认网关、DNS 解析和系统 HTTPS 连接。","muted");
    repair->addWidget(diagnostics,1);
    repairStatus = label("选择网卡后开始诊断。","metricDetail");
    repair->addWidget(repairStatus);
    auto *actions = new QHBoxLayout;
    diagnose = button("开始诊断",true); flush = button("清除 DNS 缓存"); renew = button("续租 DHCP");
    for (auto *b : {diagnose,flush,renew}) actions->addWidget(b);
    actions->addStretch();
    repair->addLayout(actions);

    auto *dns = content(2);
    dns->addWidget(label("IPv4 DNS 选优","featureName"));
    dns->addWidget(label("比较当前 DNS、阿里 DNS、DNSPod 和 Cloudflare 对三个域名的解析成功率和耗时。","muted"));
    ranking = label("尚无评测结果","section");
    dns->addWidget(ranking,1);
    choices = PanelStyle::choiceBox();
    choices->setAccessibleName("可应用的 DNS 服务器");
    dns->addWidget(choices);
    dnsStatus = label("评测完成后可选择服务器。","metricDetail");
    dns->addWidget(dnsStatus);
    auto *dnsActions = new QHBoxLayout;
    rank = button("开始评测",true); apply = button("应用所选 DNS"); restore = button("恢复原配置");
    for (auto *b : {rank,apply,restore}) dnsActions->addWidget(b);
    dnsActions->addStretch(); dns->addLayout(dnsActions);

    connect(group,&QButtonGroup::idClicked,this,[this](int id) {
        pages->setCurrentIndex(id);
        adapterBar->setVisible(id != 0);
        if (id && !interfaces->count() && !job) loadAdapters();
    });
    connect(refresh,&QPushButton::clicked,this,&NetworkPage::loadAdapters);
    connect(interfaces,&QComboBox::currentIndexChanged,this,[this] {
        choices->clear();
        ranking->setText("尚无评测结果");
        diagnostics->setText("检查网卡、IPv4 地址、默认网关、DNS 解析和系统 HTTPS 连接。");
        repairStatus->setText("准备诊断");
        auto list = adapter().value("dns").toArray().toVariantList();
        QStringList addresses;
        for (const auto &v : list) addresses << v.toString();
        dnsStatus->setText("当前 IPv4 DNS · " + (addresses.isEmpty() ? QString("无") : addresses.join("、")));
        syncActions();
    });
    connect(speedButton,&QPushButton::clicked,this,[this] { if (job) stopJob(); else startSpeed(); });
    connect(diagnose,&QPushButton::clicked,this,[this] { if (job) stopJob(); else diagnoseAdapter(); });
    connect(rank,&QPushButton::clicked,this,[this] { if (job) stopJob(); else rankDns(); });
    connect(apply,&QPushButton::clicked,this,[this] { change("apply"); });
    connect(restore,&QPushButton::clicked,this,[this] { change("restore"); });
    connect(flush,&QPushButton::clicked,this,[this] { change("flush"); });
    connect(renew,&QPushButton::clicked,this,[this] { change("renew"); });
    syncActions();
}

NetworkPage::~NetworkPage()
{
    if (job) {
        job->disconnect(this);
        job->kill();
        job->waitForFinished(1000);
    }
}

QJsonObject NetworkPage::adapter() const { return interfaces->currentData().toJsonObject(); }

void NetworkPage::loadAdapters()
{
    auto previous = adapter().value("guid").toString();
    interfaces->clear();
    ULONG size = 16384;
    QByteArray buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int n = 0; n < 3 && rc == ERROR_BUFFER_OVERFLOW; ++n) {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_INET,GAA_FLAG_INCLUDE_GATEWAYS,nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()),&size);
    }
    int selected = -1;
    DWORD best = 0;
    GetBestInterface(inet_addr("1.1.1.1"), &best);
    if (rc == NO_ERROR) {
        for (auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()); a; a = a->Next) {
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->OperStatus != IfOperStatusUp) continue;
            QUuid id(QString::fromLatin1(a->AdapterName));
            if (id.isNull()) continue;
            QJsonArray dns;
            for (auto *s=a->FirstDnsServerAddress; s; s=s->Next) {
                if (!s->Address.lpSockaddr || s->Address.lpSockaddr->sa_family != AF_INET) continue;
                char address[INET_ADDRSTRLEN];
                auto *v4 = reinterpret_cast<sockaddr_in *>(s->Address.lpSockaddr);
                if (InetNtopA(AF_INET,&v4->sin_addr,address,sizeof(address))) dns.append(QString::fromLatin1(address));
            }
            auto guid = id.toString();
            QJsonObject data{{"guid",guid},{"dns",dns},{"dhcp",bool(a->Dhcpv4Enabled)}};
            if (guid == previous || (a->IfIndex == best && selected < 0)) selected = interfaces->count();
            interfaces->addItem(QString::fromWCharArray(a->FriendlyName),data);
        }
    }
    if (selected >= 0) interfaces->setCurrentIndex(selected);
    if (!interfaces->count()) {
        repairStatus->setText("未找到已连接的 IPv4 网卡。连接网络后可刷新。");
        dnsStatus->setText(repairStatus->text());
    }
    syncActions();
}

void NetworkPage::syncActions()
{
    const bool idle = !job && !changeInProgress;
    const bool connected = !adapter().isEmpty();
    interfaces->setEnabled(idle); refresh->setEnabled(idle);
    speedButton->setEnabled(idle || speedButton->text() == "取消测速");
    diagnose->setEnabled((idle && connected) || diagnose->text() == "取消诊断");
    rank->setEnabled((idle && connected) || rank->text() == "取消评测");
    choices->setEnabled(idle && choices->count());
    apply->setEnabled(idle && connected && choices->count());
    restore->setEnabled(idle && connected && QSettings().contains(backupKey(adapter()["guid"].toString())));
    flush->setEnabled(idle); renew->setEnabled(idle && adapter()["dhcp"].toBool());
}

void NetworkPage::stopJob()
{
    if (job && !changeInProgress) { job->setProperty("stopReason","已取消"); job->kill(); }
}

void NetworkPage::run(QString program, QStringList arguments, int timeout, QByteArray input,
                      std::function<void(QByteArray)> output, std::function<void(int,QString)> done)
{
    auto *p = new QProcess(this);
    job = p;
    syncActions();
    p->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a){ a->flags |= CREATE_NO_WINDOW; });
    connect(p,&QProcess::readyReadStandardOutput,this,[p,output]{output(p->readAllStandardOutput());});
    auto finish = [this,p,output,done](int code, QString error) {
        if (job != p) return;
        auto remaining = p->readAllStandardOutput();
        if (!remaining.isEmpty()) output(remaining);
        auto reason = p->property("stopReason").toString();
        job = nullptr;
        p->deleteLater();
        done(code,reason.isEmpty() ? error : reason);
        syncActions();
    };
    connect(p,&QProcess::errorOccurred,this,[finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(-1,"无法启动 Windows 网络组件");
    });
    connect(p,&QProcess::finished,this,[p,finish](int code,QProcess::ExitStatus state){
        QString error = code ? QString::fromUtf8(p->readAllStandardError()).trimmed().left(220) : QString();
        finish(state == QProcess::NormalExit ? code : -1,error);
    });
    if (timeout > 0) QTimer::singleShot(timeout,p,[p]{
        if (p->state() != QProcess::NotRunning) { p->setProperty("stopReason","操作超时"); p->kill(); }
    });
    connect(p,&QProcess::started,this,[p,input]{ if (!input.isEmpty()) p->write(input); p->closeWriteChannel(); });
    p->start(program,arguments);
}

void NetworkPage::startSpeed()
{
    download->setText("—"); upload->setText("—");
    speedButton->setText("取消测速");
    speedPhase(0,1);
}

void NetworkPage::speedPhase(int phase, int bytes)
{
    const bool sending = phase >= 3;
    QString stage = phase == 0 ? "连接节点" : sending ? "测量上传" : "测量下载";
    speedStatus->setText(stage + "…");
    QStringList args{"--disable","--silent","--show-error","--connect-timeout","8","--max-time","25",
                     "--dump-header","-","--output","NUL","--header","Accept-Encoding: identity",
                     "--write-out","\nDESK %{http_code} %{size_download} %{size_upload} %{time_total}\n"};
    QByteArray payload;
    if (sending) {
        args << "--header" << "Content-Type: application/octet-stream" << "--data-binary" << "@-"
             << "https://speed.cloudflare.com/__up";
        payload = QByteArray(bytes, 'x');
    } else {
        args << QString("https://speed.cloudflare.com/__down?bytes=%1&nonce=%2").arg(bytes)
                   .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    }
    auto result = std::make_shared<QByteArray>();
    run(systemFile("curl.exe"),args,28000,payload,[result](QByteArray data){ result->append(data); },
        [this,result,phase,bytes,stage,sending](int code,QString error) {
        QString raw = QString::fromLatin1(*result);
        auto line = raw.section("\nDESK ",-1).simplified().split(' ');
        bool ok = code == 0 && line.size() == 4 && line[0] == "200";
        double sec = ok ? line[3].toDouble() : 0;
        if (ok) {
            ok = sec > 0 && line[sending ? 2 : 1].toLongLong() == bytes;
            if (sending) {
                static const QRegularExpression ack("(?im)^cf-meta-upload-bytes:[ \\t]*(\\d+)[ \\t]*\\r?$");
                ok = ok && ack.match(raw).captured(1).toLongLong() == bytes;
            }
        }
        if (!ok || !error.isEmpty()) {
            if (error.isEmpty()) error = line.value(0) == "200" ? "节点返回的字节数与样本不符" :
                                                   "节点响应异常（HTTP " + line.value(0) + "）";
            speedStatus->setText(stage + " · " + error);
            speedButton->setText("重新测速");
            return;
        }
        if (phase == 0) { speedPhase(1,256*1024); return; }
        if (phase == 1 || phase == 3) {
            // Choose a roughly two-second transfer after the bounded calibration request.
            int next = int(std::clamp(bytes * 2.0 / sec, double(bytes), double((sending ? 4 : 16)*1024*1024)));
            speedPhase(phase+1,next);
            return;
        }
        (sending ? upload : download)->setText(QString::number(bytes*8.0/(sec*1000000.0),'f',2));
        if (!sending) { speedPhase(3,128*1024); return; }
        static const QRegularExpression colo("(?im)^cf-meta-colo:[ \\t]*([a-z0-9-]+)");
        QString site = colo.match(raw).captured(1);
        speedStatus->setText("已完成 · Cloudflare " + site + " · 上传字节数已核验");
        speedButton->setText("重新测速");
    });
}

void NetworkPage::probe(QJsonObject request, std::function<void(QJsonObject)> output,
                        std::function<void(int,QString)> done)
{
    auto pending = std::make_shared<QByteArray>();
    auto failure = std::make_shared<QString>();
    run(shell(),shellArgs(encodedScript("networkprobe.ps1",request)),request["op"] == "rank" ? 150000 : 35000,{},
        [pending,failure,output](QByteArray data){
            pending->append(data);
            qsizetype end;
            while ((end = pending->indexOf('\n')) >= 0) {
                auto item = QJsonDocument::fromJson(pending->left(end).trimmed()).object();
                pending->remove(0,end+1);
                if (item.contains("error")) *failure = item["error"].toString();
                else if (!item.isEmpty()) output(item);
            }
        },[failure,done](int code,QString error){
            if (!failure->isEmpty()) error = *failure;
            if (code && error.isEmpty()) error = "Windows 检测失败";
            done(code,error);
        });
}

void NetworkPage::diagnoseAdapter()
{
    diagnose->setText("取消诊断");
    repairStatus->setText("正在分项检查…");
    diagnostics->clear();
    probe({{"op","diagnose"},{"guid",adapter()["guid"]}},[this](QJsonObject v){
        QString row = v["label"].toString() + "    " + v["value"].toString().simplified();
        diagnostics->setText(diagnostics->text().isEmpty() ? row : diagnostics->text()+"\n"+row);
    },[this](int code,QString error){
        repairStatus->setText(code || !error.isEmpty() ? error : "诊断完成，可按需选择修复操作。");
        diagnose->setText("重新诊断");
    });
}

void NetworkPage::rankDns()
{
    QStringList servers;
    for (const auto &v : adapter()["dns"].toArray()) servers << v.toString();
    servers << "223.5.5.5" << "119.29.29.29" << "1.1.1.1";
    servers.removeDuplicates();
    rank->setText("取消评测");
    ranking->setText("正在查询候选 DNS…"); choices->clear();
    dnsStatus->setText("按查询成功数和中位耗时排序");
    auto rows = std::make_shared<QList<QJsonObject>>();
    probe({{"op","rank"},{"servers",QJsonArray::fromStringList(servers)}},[this,rows](QJsonObject v) {
        rows->append(v);
        std::stable_sort(rows->begin(),rows->end(),[](const QJsonObject &a,const QJsonObject &b){
            if (a["passed"].toInt() != b["passed"].toInt()) return a["passed"].toInt() > b["passed"].toInt();
            return a["ms"].toDouble() < b["ms"].toDouble();
        });
        QStringList lines;
        for (const auto &r : *rows) {
            auto passed = r["passed"].toInt();
            lines << QString("%1      %2/3      %3").arg(r["server"].toString()).arg(passed)
                    .arg(passed ? QString::number(r["ms"].toDouble(),'f',1)+" ms" : QString("未解析"));
        }
        ranking->setText(lines.join('\n'));
    },[this,rows](int code,QString error) {
        rank->setText("重新评测");
        if (code || !error.isEmpty()) { dnsStatus->setText(error); return; }
        for (const auto &r : *rows) {
            if (r["passed"].toInt() > 0) choices->addItem(r["server"].toString());
        }
        dnsStatus->setText(choices->count() ? "评测完成，首选项为本次排名第一的服务器。" : "没有候选服务器成功返回 A 记录。");
    });
}

void NetworkPage::change(QString op)
{
    if (job || changeInProgress) return;
    const QString guid = adapter()["guid"].toString();
    const bool dnsChange = op == "apply" || op == "restore";
    auto *status = dnsChange ? dnsStatus : repairStatus;
    QString key = backupKey(guid);
    QSettings settings;
    QStringList expected = manualDns(guid);
    QStringList target;
    QString prompt;
    if (op == "apply") {
        target << choices->currentText();
        if (target == expected) { status->setText("所选 DNS 已在使用。"); return; }
        prompt = "将 %1 的 IPv4 DNS 设为 %2？原配置将被保存。";
        prompt = prompt.arg(interfaces->currentText(),target.first());
    } else if (op == "restore") {
        if (!settings.contains(key)) return;
        target = settings.value(key).toStringList();
        prompt = QString("将 %1 的 IPv4 DNS 恢复为 %2？").arg(interfaces->currentText(),
                         target.isEmpty() ? "自动获取" : target.join("、"));
    } else if (op == "renew") {
        prompt = "为 " + interfaces->currentText() + " 续租 DHCP 地址？网络连接可能短暂中断。";
    } else { prompt = "清除这台电脑的 DNS 解析缓存？"; }
    if (QMessageBox::question(this,"确认网络更改",prompt,QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)
            != QMessageBox::Yes) return;
    // Persist before elevation so an interrupted application can still offer recovery.
    const bool firstApply = op == "apply" && !settings.contains(key);
    if (firstApply) {
        settings.setValue(key,expected);
        settings.sync();
        if (settings.status() != QSettings::NoError) { status->setText("无法保存原 DNS 配置。"); return; }
    }
    QJsonObject request{{"op",dnsChange ? "dns" : op},{"guid",guid},
                        {"expected",QJsonArray::fromStringList(expected)},{"servers",QJsonArray::fromStringList(target)}};
    QString encoded = encodedScript("networkchange.ps1",request);
    // Elevate the Windows system interpreter. Only compiled-in operations and JSON data are passed.
    QString wrapper = QStringLiteral("try { $p=Start-Process (Join-Path $PSHOME powershell.exe) "
        "-ArgumentList '-NoLogo -NoProfile -NonInteractive -EncodedCommand %1' -Verb RunAs -WindowStyle Hidden "
        "-PassThru -Wait -ErrorAction Stop; exit $p.ExitCode } catch { exit 7 }").arg(encoded);
    status->setText("等待 Windows 授权并执行…");
    changeInProgress = true;
    run(shell(),shellArgs(encode(wrapper)),0,{},[](QByteArray){},
        [this,op,status,key,dnsChange,target,guid,expected,firstApply](int code,QString error) {
        changeInProgress = false;
        if (code || !error.isEmpty()) {
            if (firstApply && manualDns(guid) == expected) QSettings().remove(key);
            if (code == 7) error = "未获得 Windows 管理员授权";
            else if (code == 4) error = "网卡配置已变化，请刷新后重试";
            else if (code == 6) error = "系统未确认新配置，可恢复原配置";
            else if (error.isEmpty()) error = "操作失败，请检查网卡状态或系统策略";
            status->setText(error);
            return;
        }
        if (dnsChange && manualDns(guid) != target) { status->setText("配置读取结果与目标不符，可恢复原配置。"); return; }
        if (op == "restore") QSettings().remove(key);
        loadAdapters();
        if (dnsChange) status->setText(op == "restore" ? "已恢复原 IPv4 DNS 配置。" : "已应用 IPv4 DNS · "+target.join("、"));
        else if (!adapter().isEmpty()) diagnoseAdapter();
        else status->setText("操作已完成，请刷新并检查网卡状态。");
    });
}
