#include "systeminfopage.h"
#include "systemcharts.h"
#include "desktopmetrics.h"
#include "monitoreditor.h"
#include "systemsampler.h"
#include "ui/panelstyle.h"
#include <algorithm>
#include <atomic>
#include <functional>

using SystemCharts::LevelMeter;
using SystemCharts::Signal;
using SystemCharts::Sparkline;

namespace
{
const std::array<QString, 3> resourceNames = {"内存", "CPU", "GPU"};

QLabel *label(const QString &text, const char *role)
{
    auto *item = new QLabel(text);
    item->setObjectName(role);
    return item;
}

QVBoxLayout *cardContent(QBoxLayout *parent, QString title, PanelStyle::Glyph glyph, QLayout *controls = nullptr)
{
    auto *card = PanelStyle::surfaceCard();
    parent->addWidget(card);
    auto *box = new QVBoxLayout(card);
    box->setContentsMargins(20, 13, 20, 13);
    box->setSpacing(10);
    auto *head = PanelStyle::sectionHeading(title, glyph);
    if (controls)
        head->addLayout(controls);
    box->addLayout(head);
    return box;
}

QString rate(double speed)
{
    if (speed < 0)
        return QStringLiteral("—");
    if (speed < 1024)
        return QString::number(qRound64(speed)) + " B/s";
    return QLocale::c().formattedDataSize(qRound64(speed), 1, QLocale::DataSizeIecFormat) + "/s";
}
} // namespace

class SamplingThread final : public QThread
{
  public:
    std::atomic<SystemSampler::Mode> demand{SystemSampler::Mode::Basic};
    std::function<void(SystemSample)> publish;
    void run() override
    {
        SystemSampler sampler;
        QTimer timer;
        timer.setInterval(SystemCharts::sampleIntervalMs);
        timer.setTimerType(Qt::PreciseTimer);
        auto read = [&] {
            if (!isInterruptionRequested())
                publish(sampler.read(demand.load()));
        };
        QObject::connect(&timer, &QTimer::timeout, &timer, read);
        timer.start();
        read();
        if (!isInterruptionRequested())
            exec();
    }
};

SystemInfoPage::SystemInfoPage(QWidget *parent) : QScrollArea(parent)
{
    setWidgetResizable(true);
    setAccessibleName("系统信息");
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(PanelStyle::workspaceInset, 0, PanelStyle::workspaceInset, PanelStyle::workspaceInset);
    layout->setSpacing(14);
    desktop = new DesktopMetrics(this);
    desktop->sensorDemandChanged = [this] { syncDemand(); };
    auto *toolbar = PanelStyle::adaptiveRow(*layout, 752, 8);
    toolbar->addLayout(PanelStyle::sectionHeading("桌面监控", PanelStyle::Glyph::Device), 1);
    desktopStyle = PanelStyle::choiceBox();
    desktopStyle->setObjectName("desktopStyle");
    desktopStyle->setMinimumWidth(136);
    desktopStyle->setAccessibleName("桌面监控样式");
    desktopStyle->addItems(Monitor::styleNames);
    desktopSwitch = PanelStyle::toggle("显示桌面监控");
    desktopSwitch->setObjectName("desktopSwitch");
    desktopSwitch->setChecked(QSettings().value("monitor/desktop/visible", false).toBool());
    auto *controls = new QHBoxLayout;
    toolbar->addLayout(controls);
    auto action = [&](const QString &name, const QString &id) {
        auto *tool = new QToolButton;
        tool->setObjectName("level");
        tool->setAccessibleName(id);
        tool->setText(name);
        tool->setCursor(Qt::PointingHandCursor);
        tool->setFocusPolicy(Qt::StrongFocus);
        tool->setMinimumHeight(34);
        controls->addWidget(tool);
        return tool;
    };
    auto *unlock = action("解除穿透", "解除鼠标穿透");
    unlock->setCheckable(true);
    unlock->setChecked(true);
    connect(unlock, &QToolButton::clicked, this, [this, unlock] {
        desktop->unlock();
        unlock->setChecked(true);
    });
    auto *hardware = action("硬件信息", "硬件信息");
    connect(hardware, &QToolButton::clicked, this, [this] { desktop->configure(Monitor::HardwarePage); });
    auto *custom = action("自定义挂件", "自定义桌面监控");
    connect(custom, &QToolButton::clicked, this, [this] { desktop->configure(); });
    auto *display = new QHBoxLayout;
    toolbar->addLayout(display);
    auto *target = PanelStyle::choiceBox();
    target->setObjectName("desktopTarget");
    target->setAccessibleName("当前挂件");
    target->setMinimumWidth(134);
    display->addWidget(target);
    connect(target, &QComboBox::currentIndexChanged, this, [this](int i) { desktop->select(i); });
    display->addWidget(desktopStyle);
    display->addWidget(desktopSwitch);
    desktopSwitch->setProperty("deskFocusRing", true);
    desktop->optionsChanged = [this, unlock, custom, target] {
        unlock->setVisible(desktop->through());
        auto &layout = desktop->layout();
        QSignalBlocker refresh(target);
        target->clear();
        for (const auto &w : layout.widgets)
            target->addItem(w.name + (w.visible ? "" : "（隐藏）"));
        target->setCurrentIndex(layout.current);
        target->setVisible(layout.widgets.size() > 1);
        target->setToolTip(layout.active().name);
        QSignalBlocker block(desktopStyle);
        desktopStyle->setCurrentIndex(layout.active().style);
        desktopStyle->setToolTip("切换「" + layout.active().name + "」的样式");
        custom->setText(layout.widgets.size() == 1 ? QStringLiteral("自定义挂件")
                                                   : QString("管理挂件 · %1").arg(layout.widgets.size()));
    };
    desktop->optionsChanged();
    desktop->toggle = [this](bool on) { desktopSwitch->setChecked(on); };
    connect(desktopSwitch, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("monitor/desktop/visible", on);
        syncDesktop();
    });
    connect(desktopStyle, &QComboBox::currentIndexChanged, this, [this](int mode) {
        if (mode >= 0)
            desktop->changeStyle(mode);
    });
    metrics = new QHBoxLayout;
    metrics->setSpacing(16);
    for (Signal s : {Signal::Cpu, Signal::Memory, Signal::Gpu})
    {
        auto *frame = PanelStyle::surfaceCard();
        frame->setMinimumHeight(136);
        metrics->addWidget(frame, 1);
        auto *metric = new QHBoxLayout(frame);
        metric->setContentsMargins(20, 16, 20, 16);
        auto *stack = new QVBoxLayout;
        stack->addWidget(label(resourceNames[s], "section"));
        readings[s] = label("—", "metricValue");
        readings[s]->setAccessibleName(resourceNames[s] + "占用");
        stack->addWidget(readings[s]);
        details[s] = label("等待采样", "metricDetail");
        stack->addWidget(details[s]);
        metric->addLayout(stack, 1);
        meters[s] = new LevelMeter(s);
        metric->addWidget(meters[s], 0, Qt::AlignVCenter);
    }
    layout->addLayout(metrics);

    lower = new QHBoxLayout;
    lower->setSpacing(14);
    auto *header = new QHBoxLayout;
    header->addWidget(label("每秒更新", "muted"));
    auto *history = cardContent(lower, "资源趋势", PanelStyle::Glyph::Activity, header);
    for (Signal s : {Signal::Cpu, Signal::Memory, Signal::Gpu})
    {
        auto *row = new QHBoxLayout;
        auto *name = label(resourceNames[s], "muted");
        name->setFixedWidth(36);
        row->addWidget(name);
        charts[s] = new Sparkline(s);
        charts[s]->setAccessibleName(QString("%1最近 %2 秒使用率，范围 0 到 100%")
                                         .arg(resourceNames[s])
                                         .arg(SystemCharts::resourceHistorySeconds));
        row->addWidget(charts[s]);
        history->addLayout(row, 1);
    }
    auto *axis = new QHBoxLayout;
    axis->addSpacing(42);
    axis->addWidget(label(QString("%1 秒前").arg(SystemCharts::resourceHistorySeconds), "metricDetail"));
    axis->addStretch();
    axis->addWidget(label("现在", "metricDetail"));
    history->addLayout(axis);
    auto *networkHeader = new QHBoxLayout;
    networkDetail = label("等待采样", "metricDetail");
    networkHeader->addWidget(networkDetail);
    auto *network = cardContent(lower, "当前网速", PanelStyle::Glyph::Network, networkHeader);
    lower->setStretch(0, 6);
    lower->setStretch(1, 5);
    for (Signal s : {Signal::Download, Signal::Upload})
    {
        auto *section = new QHBoxLayout;
        section->setSpacing(3);
        auto *row = new QVBoxLayout;
        const QString name = s == Signal::Download ? "下载" : "上传";
        row->addWidget(label(s == Signal::Download ? "↓ 下载" : "↑ 上传", "muted"));
        auto *value = label("—", "speedValue");
        speeds[s - Signal::Download] = value;
        value->setAccessibleName(name + "速率");
        row->addWidget(value);
        value->setMinimumWidth(130);
        section->addLayout(row);
        charts[s] = new Sparkline(s);
        charts[s]->setAccessibleName(name + "最近一分钟速度趋势");
        charts[s]->setAccessibleDescription("按该方向峰值缩放");
        section->addWidget(charts[s], 1);
        network->addLayout(section, 1);
    }
    layout->addLayout(lower, 1);
    setWidget(body);
    body->setAutoFillBackground(false);
    viewport()->setAutoFillBackground(false);
    arrangeCards();
    clock.start();
    chartMotion = new QVariantAnimation(this);
    chartMotion->setStartValue(0.);
    chartMotion->setEndValue(1.);
    chartMotion->setDuration(440);
    chartMotion->setEasingCurve(QEasingCurve::InOutCubic);
    connect(chartMotion, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        for (auto *chart : charts)
            chart->setProgress(v.toDouble());
    });
}

void SystemInfoPage::syncDesktop()
{
    desktop->present(samplingEnabled && desktopSwitch->isChecked());
}

SystemInfoPage::~SystemInfoPage()
{
    delete desktop;
    if (worker)
    {
        worker->requestInterruption();
        worker->quit();
        worker->wait();
        delete worker;
    }
}

void SystemInfoPage::setTaskbarGpu(bool enabled)
{
    taskbarGpu = enabled;
    syncDemand();
}

void SystemInfoPage::syncDemand()
{
    if (!worker)
        return;
    using Mode = SystemSampler::Mode;
    worker->demand = desktop->needsGpuSensors() ? Mode::Sensors :
                     desktop->needsDetails() ? Mode::Desktop :
                     taskbarGpu || chartRequested ? Mode::Graphics : Mode::Basic;
}

void SystemInfoPage::syncSampling()
{
    if (worker)
    {
        if (!samplingEnabled)
        {
            worker->requestInterruption();
            worker->quit();
        }
        return;
    }
    if (!samplingEnabled)
        return;
    worker = new SamplingThread;
    syncDemand();
    worker->setParent(this);
    worker->publish = [this, generation = samplingGeneration](SystemSample sample) {
        QMetaObject::invokeMethod(
            this,
            [this, generation, sample] {
                if (samplingEnabled && samplingGeneration == generation)
                {
                    if (sampleReady)
                        sampleReady(sample);
                    display(sample);
                }
            },
            Qt::QueuedConnection);
    };
    connect(worker, &QThread::finished, this, [this] {
        worker->wait();
        worker->deleteLater();
        worker = nullptr;
        syncSampling();
    });
    worker->start();
}

void SystemInfoPage::display(const SystemSample &s)
{
    if (hasReading && s.warmingUp)
        return;
    latest = s;
    const bool visible = isVisible() && !window()->isMinimized();
    if (visible)
        updateLabels(s);
    chartMotion->stop();
    const bool animate = hasReading && visible && PanelStyle::motionEnabled();
    const auto now = clock.elapsed();
    desktop->sample(s, now);
    const std::array<double, 5> values = {s.memory, s.cpu, s.gpu, s.download, s.upload};
    for (size_t i = 0; i < charts.size(); ++i)
    {
        charts[i]->append(values[i], now);
        if (visible)
            charts[i]->setProgress(animate ? 0. : 1.);
    }
    if (animate)
        chartMotion->start();
    hasReading = true;
}

void SystemInfoPage::updateLabels(const SystemSample &s)
{
    const QString pending = s.warmingUp ? "等待采样" : "暂不可用";
    const auto gib = [](quint64 bytes) { return QString::number(bytes / 1073741824., 'f', 1); };
    const std::array<double, 5> values = {s.memory, s.cpu, s.gpu, s.download, s.upload};
    for (Signal id : {Signal::Memory, Signal::Cpu, Signal::Gpu})
    {
        const double v = values[id];
        readings[id]->setText(v < 0 ? QStringLiteral("—")
                                    : QStringLiteral("%1<span style='font-size:14px'> %</span>").arg(qRound(v)));
        meters[id]->setReading(v);
        const auto unavailable = id == Signal::Gpu && s.gpuPending ? QStringLiteral("等待采样") : pending;
        readings[id]->setAccessibleDescription(v < 0 ? unavailable : QString::number(v, 'f', 1) + "%");
    }
    details[Signal::Memory]->setText(s.memory < 0 ? pending
                                                  : QString("%1 / %2 GiB").arg(gib(s.usedBytes), gib(s.totalBytes)));
    details[Signal::Cpu]->setText(s.cpu < 0 ? pending : "处理器总使用率");
    details[Signal::Gpu]->setText(s.gpu < 0 ? readings[Signal::Gpu]->accessibleDescription() : "最繁忙引擎");
    speeds[0]->setText(rate(s.download));
    speeds[1]->setText(rate(s.upload));
    networkDetail->setText(s.networkDetail.isEmpty() ? pending : s.networkDetail);
}

void SystemInfoPage::showEvent(QShowEvent *event)
{
    QScrollArea::showEvent(event);
    // Keep the chart continuous once opened, including while in the tray.
    chartRequested = true;
    syncDemand();
    if (hasReading)
        updateLabels(latest);
}

void SystemInfoPage::arrangeCards()
{
    const int width = viewport()->width();
    lower->setDirection(QBoxLayout::TopToBottom);
    metrics->setDirection(width < 786 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

void SystemInfoPage::setSamplingEnabled(bool enabled)
{
    if (samplingEnabled == enabled)
        return;
    samplingEnabled = enabled;
    ++samplingGeneration;
    hasReading = false;
    chartRequested = isVisible();
    syncDesktop();
    syncSampling();
}

void SystemInfoPage::hideEvent(QHideEvent *event)
{
    QScrollArea::hideEvent(event);
    chartMotion->stop();
    for (auto *chart : charts)
        chart->setProgress(1.);
}

void SystemInfoPage::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);
    arrangeCards();
}
