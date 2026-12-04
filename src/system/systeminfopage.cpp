#include "systeminfopage.h"
#include "systemcharts.h"
#include "systemsampler.h"
#include "ui/panelstyle.h"
#include <algorithm>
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
    box->setContentsMargins(20, 15, 20, 17);
    box->setSpacing(12);
    auto *head = new QHBoxLayout;
    head->setSpacing(7);
    // The leading icon follows the text palette when the user switches themes.
    class HeadingIcon final : public QWidget
    {
        PanelStyle::Glyph glyph;
      public:
        explicit HeadingIcon(PanelStyle::Glyph g) : glyph(g) { setFixedSize(19, 19); }
        void paintEvent(QPaintEvent *) override
        {
            QPainter p(this);
            PanelStyle::icon(glyph, false, palette().color(QPalette::WindowText)).paint(&p, rect());
        }
    };
    head->addWidget(new HeadingIcon(glyph));
    head->addWidget(label(title, "section"));
    head->addStretch();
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
    return QLocale::c().formattedDataSize(qRound64(speed), 1, QLocale::DataSizeIecFormat)
               .replace(QStringLiteral("KiB"), QStringLiteral("kb")) + "/s";
}
}

class SamplingThread final : public QThread
{
  public:
    std::function<void(SystemSample)> publish;
    void run() override
    {
        SystemSampler sampler;
        QTimer timer;
        timer.setInterval(SystemCharts::sampleIntervalMs);
        timer.setTimerType(Qt::PreciseTimer);
        auto read = [&] {
            if (!isInterruptionRequested())
                publish(sampler.read());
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
    layout->setContentsMargins(PanelStyle::workspaceInset, PanelStyle::controlGap, PanelStyle::workspaceInset, PanelStyle::cardInset);
    layout->setSpacing(PanelStyle::cardGap);
    layout->addWidget(label("系统信息", "pageTitle"));
    auto *header = new QHBoxLayout;
    header->addWidget(label("每秒更新", "muted"));
    auto *overview = cardContent(layout, "设备状态", PanelStyle::Glyph::Device, header);
    metrics = new QHBoxLayout;
    metrics->setSpacing(16);
    for (Signal s : {Signal::Memory, Signal::Cpu, Signal::Gpu})
    {
        auto *metric = new QHBoxLayout;
        metric->setSpacing(11);
        meters[s] = new LevelMeter(s);
        metric->addWidget(meters[s], 0, Qt::AlignVCenter);
        auto *stack = new QVBoxLayout;
        stack->setSpacing(1);
        stack->addWidget(label(s == Signal::Memory ? "系统内存占用" : resourceNames[s] + " 占用", "muted"));
        readings[s] = label("—", "metricValue");
        readings[s]->setAccessibleName(resourceNames[s] + "占用");
        stack->addWidget(readings[s]);
        details[s] = label("等待采样", "metricDetail");
        stack->addWidget(details[s]);
        metric->addLayout(stack, 1);
        metrics->addLayout(metric, 1);
    }
    overview->addLayout(metrics);

    lower = new QHBoxLayout;
    lower->setSpacing(14);
    auto *history = cardContent(lower, "资源趋势", PanelStyle::Glyph::Activity);
    for (Signal s : {Signal::Memory, Signal::Cpu, Signal::Gpu})
    {
        auto *row = new QHBoxLayout;
        auto *name = label(resourceNames[s], "muted");
        name->setFixedWidth(36);
        row->addWidget(name);
        charts[s] = new Sparkline(s);
        charts[s]->setAccessibleName(QString("%1最近 %2 秒使用率，范围 0 到 100%").arg(resourceNames[s]).arg(SystemCharts::resourceHistorySeconds));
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
        auto *section = new QVBoxLayout;
        section->setSpacing(3);
        auto *row = new QHBoxLayout;
        const QString name = s == Signal::Download ? "下载" : "上传";
        row->addWidget(label(s == Signal::Download ? "↓ 下载" : "↑ 上传", "muted"));
        row->addStretch();
        auto *value = label("—", "speedValue");
        speeds[s - Signal::Download] = value;
        value->setAccessibleName(name + "速率");
        row->addWidget(value);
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

SystemInfoPage::~SystemInfoPage()
{
    if (worker)
    {
        worker->requestInterruption();
        worker->quit();
        worker->wait();
        delete worker;
    }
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
    const QString pending = s.warmingUp ? "等待采样" : "暂不可用";
    const auto gib = [](quint64 bytes) { return QString::number(bytes / 1073741824., 'f', 1); };
    const std::array<double, 5> values = {s.memory, s.cpu, s.gpu, s.download, s.upload};
    for (Signal id : {Signal::Memory, Signal::Cpu, Signal::Gpu})
    {
        const double v = values[id];
        readings[id]->setText(v < 0 ? QStringLiteral("—") :
            QStringLiteral("%1<span style='font-size:14px'> %</span>").arg(qRound(v)));
        meters[id]->setReading(v);
        readings[id]->setAccessibleDescription(v < 0 ? pending : QString::number(v, 'f', 1) + "%");
    }
    details[Signal::Memory]->setText(s.memory < 0 ? pending : QString("%1 / %2 GiB").arg(gib(s.usedBytes), gib(s.totalBytes)));
    details[Signal::Cpu]->setText(s.cpu < 0 ? pending : "处理器总使用率");
    details[Signal::Gpu]->setText(s.gpu < 0 ? pending : "最繁忙引擎");
    speeds[0]->setText(rate(s.download));
    speeds[1]->setText(rate(s.upload));
    networkDetail->setText(s.networkDetail.isEmpty() ? pending : s.networkDetail);
    chartMotion->stop();
    const bool animate = hasReading && isVisible() && !window()->isMinimized() && PanelStyle::motionEnabled();
    const auto now = clock.elapsed();
    for (size_t i = 0; i < charts.size(); ++i)
    {
        charts[i]->append(values[i], now);
        charts[i]->setProgress(animate ? 0. : 1.);
    }
    if (animate)
        chartMotion->start();
    hasReading = true;
}

void SystemInfoPage::arrangeCards()
{
    const int width = viewport()->width();
    lower->setDirection(width < 620 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    metrics->setDirection(width < 480 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

void SystemInfoPage::setSamplingEnabled(bool enabled)
{
    if (samplingEnabled == enabled)
        return;
    samplingEnabled = enabled;
    ++samplingGeneration;
    hasReading = false;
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


