#include "timedscreenshot.h"
#include "capture.h"
#include "regionreader.h"
#include "selectionoverlay.h"
#include "ui/panelstyle.h"
#include <QtWidgets>
#include <algorithm>
#include <dwmapi.h>
#include <stdexcept>
#include <utility>

namespace
{
struct NumberSetting
{
    const char *key;
    int minimum, maximum;
};

constexpr char modeKey[] = "capture/timedMode";
constexpr NumberSetting intervalSetting{"capture/burstInterval", 1, TimedScreenshotOptions::maximumInterval};
constexpr NumberSetting countSetting{"capture/burstCount", TimedScreenshotOptions::minimumCount,
                                     TimedScreenshotOptions::maximumCount};
constexpr NumberSetting delaySetting{"capture/delay", 1, TimedScreenshotOptions::maximumDelay};

int numberDefault(const QSettings &settings, NumberSetting setting, int fallback)
{
    bool valid = false;
    const int stored = settings.value(setting.key, fallback).toInt(&valid);
    return valid ? qBound(setting.minimum, stored, setting.maximum) : fallback;
}
}

TimedScreenshotOptions timedScreenshotDefaults(const QSettings &settings)
{
    TimedScreenshotOptions options;
    if (settings.value(modeKey).toInt() == TimedScreenshotOptions::Delayed)
        options.mode = TimedScreenshotOptions::Delayed;
    options.intervalSeconds = numberDefault(settings, intervalSetting, options.intervalSeconds);
    options.count = numberDefault(settings, countSetting, options.count);
    options.delaySeconds = numberDefault(settings, delaySetting, options.delaySeconds);
    return options;
}

namespace
{
class CaptureTimeline final : public QWidget
{
  public:
    int interval = 0, count = 0;
    CaptureTimeline() { setFixedHeight(43); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto &t = PanelStyle::tokens();
        const int labels = qMin(count, qBound(2, width()/66, 5));
        const int margin = qMin(width()/4, fontMetrics().horizontalAdvance(QString::number(count*interval)+" 秒")/2+4);
        if (count > 1)
        {
            p.setPen(QPen(t.divider,1.5));
            p.drawLine(margin,10,width()-margin,10);
        }
        auto f = font();
        f.setPixelSize(12);
        p.setFont(f);
        for (int i=0; i<labels; ++i)
        {
            const int index = labels == 1 ? 0 : qRound(i*(count-1.)/(labels-1));
            const int x = count == 1 ? width()/2 : margin+index*(width()-2*margin)/(count-1);
            p.setPen(Qt::NoPen);
            p.setBrush(t.link);
            p.drawEllipse(QPoint(x,10),4,4);
            p.setPen(t.placeholder);
            p.drawText(QRect(x-48,18,96,22),Qt::AlignCenter,QString("%1 秒").arg((index+1)*interval));
        }
    }
};
}

void addTimedScreenshotDefaults(QVBoxLayout &layout, QSettings &settings)
{
    const auto saved = timedScreenshotDefaults(settings);
    auto *mode = PanelStyle::sectionTabs();
    mode->setAccessibleName("定时截图默认方式");
    mode->addTab("延时截图");
    mode->addTab("连续截图");
    mode->setCurrentIndex(saved.mode == TimedScreenshotOptions::Burst ? 1 : 0);
    auto *title = new QHBoxLayout;
    auto *mark = new QLabel;
    mark->setObjectName("sectionIcon");
    mark->setProperty("sectionIcon", int(PanelStyle::Glyph::Timer));
    title->addWidget(mark);
    auto *label = new QLabel("定时截图");
    label->setObjectName("cardName");
    title->addWidget(label,1);
    title->addWidget(mode);
    layout.addLayout(title);
    auto *parameters = new QFormLayout;
    parameters->setVerticalSpacing(10);
    parameters->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout.addLayout(parameters);
    auto addNumber = [&](const QString &name, const QString &unit, NumberSetting setting, int value) {
        auto *field = new QSpinBox;
        field->setAccessibleName(name);
        field->setRange(setting.minimum, setting.maximum);
        field->setSuffix(unit);
        field->setKeyboardTracking(false);
        field->setButtonSymbols(QAbstractSpinBox::NoButtons);
        field->setAlignment(Qt::AlignCenter);
        field->setValue(value);
        auto *row = new QHBoxLayout;
        row->setSpacing(3);
        row->addStretch();
        auto step = [&](QString sign, int offset) {
            auto *b = new QPushButton(sign);
            b->setAccessibleName((offset>0 ? "增加" : "减少")+name);
            b->setFixedWidth(32);
            b->setAutoRepeat(true);
            row->addWidget(b);
            QObject::connect(b,&QPushButton::clicked,field,[field,offset]{ field->stepBy(offset); });
        };
        step("−",-1);
        field->setFixedWidth(86);
        row->addWidget(field);
        step("+",1);
        auto *caption = new QLabel(name);
        caption->setBuddy(field);
        parameters->addRow(caption,row);
        QObject::connect(field, &QSpinBox::valueChanged, field, [&settings, setting](int n) {
            settings.setValue(setting.key, n);
        });
        return field;
    };
    auto *delay = addNumber("延时时间", " 秒", delaySetting, saved.delaySeconds);
    auto *interval = addNumber("截图间隔", " 秒", intervalSetting, saved.intervalSeconds);
    auto *count = addNumber("截图次数", " 张", countSetting, saved.count);
    auto *timeline = new CaptureTimeline;
    layout.addStretch();
    layout.addWidget(timeline);
    auto *hint = new QLabel("框选区域后，在工具栏选择「定时截图」启动。");
    hint->setObjectName("muted");
    hint->setWordWrap(true);
    layout.addWidget(hint);
    auto refresh = [=] {
        const bool burst = mode->currentIndex() == 1;
        parameters->setRowVisible(0,!burst);
        parameters->setRowVisible(1,burst);
        parameters->setRowVisible(2,burst);
        timeline->count = burst ? count->value() : 1;
        timeline->interval = burst ? interval->value() : delay->value();
        timeline->update();
    };
    for (auto *field : {delay,interval,count})
        QObject::connect(field,&QSpinBox::valueChanged,timeline,refresh);
    QObject::connect(mode,&QTabBar::currentChanged,timeline,[&settings,refresh](int index){
        settings.setValue(modeKey,index ? TimedScreenshotOptions::Burst : TimedScreenshotOptions::Delayed);
        refresh();
    });
    refresh();
}

struct TimedScreenshot::Delay
{
    SelectionOverlay outline;
    QFrame badge{nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                             Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint};
    QLabel *remaining = new QLabel;
    std::function<void()> capture;
    int displayed = -1;

    Delay(TimedScreenshot &job, const QRect &area, const QList<MonitorTile> &monitors,
          int seconds, std::function<void()> callback)
        : outline(monitors, area, SelectionOverlay::Mode::Countdown), capture(std::move(callback))
    {
        const auto &theme = PanelStyle::tokens();
        badge.setObjectName("timedScreenshotCountdown");
        badge.setAccessibleName("延时截图倒计时");
        badge.setAttribute(Qt::WA_ShowWithoutActivating);
        badge.setStyleSheet(QString(
            "QFrame#timedScreenshotCountdown{background:%1;color:%2;border:1px solid %3;border-radius:8px;}"
            "QLabel{color:%2;} QLabel#timedScreenshotSeconds{color:%4;font-size:16px;font-weight:600;}"
            "QPushButton{background:%5;color:%2;border:0;padding:4px 8px;border-radius:5px;}"
            "QPushButton:hover{background:%6;}")
            .arg(PanelStyle::cssColor(theme.hudSurface), PanelStyle::cssColor(theme.hudInk),
                 PanelStyle::cssColor(theme.hudBorder), PanelStyle::cssColor(theme.hudAccent),
                 PanelStyle::cssColor(theme.hudHover), PanelStyle::cssColor(theme.hudPressed)));

        auto *row = new QHBoxLayout(&badge);
        row->setContentsMargins(10, 5, 6, 5);
        row->setSpacing(8);
        row->addWidget(new QLabel("延时截图"));
        remaining->setObjectName("timedScreenshotSeconds");
        remaining->setAlignment(Qt::AlignCenter);
        row->addWidget(remaining);
        auto *cancel = new QPushButton("取消");
        cancel->setAccessibleName("取消延时截图");
        cancel->setFocusPolicy(Qt::NoFocus);
        cancel->setCursor(Qt::PointingHandCursor);
        row->addWidget(cancel);
        update(seconds);

        const QPointer<QWidget> currentBadge(&badge);
        QObject::connect(cancel, &QPushButton::clicked, &job, [currentBadge, &job] {
            if (currentBadge)
                job.cancel();
        }, Qt::QueuedConnection);
        auto layoutChanged = [currentBadge, &job] {
            QTimer::singleShot(0, &job, [currentBadge, &job] {
                if (currentBadge)
                    job.cancel("显示器布局已变化，延时截图已停止");
            });
        };
        for (const auto &tile : monitors)
            QObject::connect(tile.screen, &QScreen::geometryChanged, &badge, layoutChanged);
        QObject::connect(qApp, &QGuiApplication::screenRemoved, &badge, layoutChanged);

        const auto tile = std::max_element(monitors.cbegin(), monitors.cend(), [&area](const auto &a, const auto &b) {
            const auto first = area.intersected(a.physical), second = area.intersected(b.physical);
            return qint64(first.width()) * first.height() < qint64(second.width()) * second.height();
        });
        badge.setScreen(tile->screen);
        badge.adjustSize();
        const auto selection = area.intersected(tile->physical);
        const auto screen = tile->screen->geometry();
        const auto available = tile->screen->availableGeometry();
        const qreal sx = qreal(screen.width()) / tile->physical.width();
        const qreal sy = qreal(screen.height()) / tile->physical.height();
        constexpr int gap = 8;
        const int cx = screen.x() + qRound((selection.center().x() - tile->physical.x()) * sx);
        const int top = screen.y() + qRound((selection.top() - tile->physical.y()) * sy);
        const int bottom = screen.y() + qRound((selection.bottom() + 1 - tile->physical.y()) * sy);
        const int minY = available.top() + gap;
        const int maxY = qMax(minY, available.bottom() + 1 - badge.height() - gap);
        const int above = top - badge.height() - gap, below = bottom + gap;
        const int y = above >= minY ? above : below <= maxY ? below : top + gap;
        const int minX = available.left() + gap;
        const int maxX = qMax(minX, available.right() + 1 - badge.width() - gap);
        badge.move(qBound(minX, cx - badge.width() / 2, maxX), qBound(minY, y, maxY));
        badge.show();
    }

    void update(int seconds)
    {
        if (seconds != displayed)
        {
            displayed = seconds;
            remaining->setText(QString("%1 秒").arg(seconds));
        }
    }
};

struct TimedScreenshot::Batch
{
    QRect region;
    QList<DesktopDisplay> displays;
    QList<QRect> masks;
    QString destination, directory, cancellation;
    int interval, count, saved = 0;
    RegionReader reader;
    QElapsedTimer lastGrab;

    Batch(QRect area, QList<DesktopDisplay> screens, QString output, const TimedScreenshotOptions &options)
        : region(area), displays(std::move(screens)), masks(displayMasks(region, displayBounds(displays))),
          destination(std::move(output)), interval(options.intervalSeconds * 1000), count(options.count), reader(region)
    {}
};

TimedScreenshot::TimedScreenshot(QWidget &owner) : owner(owner)
{
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, &TimedScreenshot::next);
    countdownRefresh.setInterval(100);
    connect(&countdownRefresh, &QTimer::timeout, this, [this] { delayed->update(remainingSeconds()); });
}

TimedScreenshot::~TimedScreenshot()
{
    if (writer)
        writer->wait();
}

bool TimedScreenshot::busy() const
{
    return batch || delayed;
}

int TimedScreenshot::remainingSeconds() const
{
    return (qMax(0, timer.remainingTime()) + 999) / 1000;
}

QString TimedScreenshot::status() const
{
    const int seconds = remainingSeconds();
    if (delayed)
        return QString("延时截图 · %1 秒后截取选区").arg(seconds);
    if (!batch)
        return {};
    if (!batch->cancellation.isEmpty())
        return QStringLiteral("正在结束连续截图");
    return writer ? QString("连续截图 · 正在保存第 %1 张").arg(batch->saved + 1)
                  : QString("连续截图 · 已保存 %1 / %2 · 下张 %3 秒")
                        .arg(batch->saved).arg(batch->count).arg(seconds);
}

void TimedScreenshot::startBurst(QRect region, QList<DesktopDisplay> displays, const QString &destination,
                                const TimedScreenshotOptions &options)
{
    if (busy())
        return;
    if (region.isEmpty() || displays.isEmpty())
        throw std::runtime_error("未找到可截图的选区，请重新框选。");
    batch = std::make_unique<Batch>(region, std::move(displays), destination, options);
    timer.start(batch->interval);
    if (changed)
        changed();
}

void TimedScreenshot::startDelay(const QRect &area, const QList<MonitorTile> &monitors, int seconds,
                                 std::function<void()> onTimeout)
{
    if (busy())
        return;
    if (area.isEmpty() || monitors.isEmpty())
        throw std::runtime_error("未找到可截图的选区，请重新框选。");
    delayed = std::make_unique<Delay>(*this, area, monitors, seconds, std::move(onTimeout));
    timer.start(seconds * 1000);
    countdownRefresh.start();
    if (changed)
        changed();
}

void TimedScreenshot::cancel(const QString &reason)
{
    if (!busy())
        return;
    timer.stop();
    if (batch)
    {
        batch->cancellation = reason.isEmpty() ? QStringLiteral("已取消连续截图") : reason;
        if (!writer)
            finishBatch(batch->cancellation);
        else if (changed)
            changed();
        return;
    }
    countdownRefresh.stop();
    delayed.reset();
    if (completed)
        completed(reason.isEmpty() ? QStringLiteral("已取消延时截图") : reason, {}, false);
}

void TimedScreenshot::next()
{
    // Leave the app's own menus and dialogs usable, particularly the tray cancel action.
    if (QApplication::activePopupWidget() || QApplication::activeModalWidget())
    {
        timer.start(200);
        return;
    }
    if (delayed)
    {
        countdownRefresh.stop();
        auto run = std::move(delayed->capture);
        delayed.reset();
        if (changed)
            changed();
        DwmFlush();
        run();
        return;
    }
    if (!batch)
        return;
    if (!selectedDisplaysAvailable(batch->displays, desktopDisplays()))
    {
        finishBatch("所选显示器布局已变化，连续截图已停止", true);
        return;
    }

    QImage image;
    {
        RECT bounds{};
        const bool hidePanel = owner.isVisible() && !owner.isMinimized() &&
            GetWindowRect(reinterpret_cast<HWND>(owner.winId()), &bounds) &&
            batch->region.intersects(QRect(bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top));
        const bool showWithoutFocus = owner.testAttribute(Qt::WA_ShowWithoutActivating);
        if (hidePanel)
            owner.hide();
        const auto restorePanel = qScopeGuard([&] {
            if (hidePanel)
            {
                owner.setAttribute(Qt::WA_ShowWithoutActivating);
                owner.show();
                owner.setAttribute(Qt::WA_ShowWithoutActivating, showWithoutFocus);
            }
        });
        batch->lastGrab.start();
        DwmFlush();
        image = batch->reader.read().copy();
    }
    if (image.isNull())
    {
        finishBatch("无法截取选区，连续截图已停止", true);
        return;
    }

    if (batch->directory.isEmpty())
    {
        const auto name = QString("连续截图_%1_%2")
            .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz"),
                 QUuid::createUuid().toString(QUuid::Id128).left(8));
        const QDir root(batch->destination);
        if (!QDir().mkpath(root.absolutePath()) || !root.mkdir(name))
        {
            finishBatch("无法创建连续截图文件夹，请检查保存位置", true);
            return;
        }
        batch->directory = root.absoluteFilePath(name);
    }
    const auto file = QDir(batch->directory).filePath(QString("%1.png").arg(batch->saved + 1, 4, 10, QLatin1Char('0')));
    auto error = std::make_shared<QString>();
    writer = QThread::create([image = std::move(image), masks = batch->masks, file, error]() mutable {
        if (!masks.isEmpty())
        {
            QPainter painter(&image);
            for (const auto &mask : masks)
                painter.fillRect(mask, Qt::black);
        }
        *error = saveScreenshotPng(image, file);
    });
    writer->setParent(this);
    connect(writer, &QThread::finished, this, [this, error] {
        std::exchange(writer, nullptr)->deleteLater();
        saved(*error);
    });
    writer->start();
    if (changed)
        changed();
}

void TimedScreenshot::saved(const QString &error)
{
    if (!error.isEmpty())
    {
        finishBatch("保存截图失败：" + error, true);
        return;
    }
    ++batch->saved;
    if (!batch->cancellation.isEmpty())
        finishBatch(batch->cancellation);
    else if (batch->saved == batch->count)
        finishBatch("连续截图完成");
    else
    {
        const auto elapsed = batch->lastGrab.elapsed();
        timer.start(int(qMax<qint64>(0, batch->interval - elapsed)));
        if (changed)
            changed();
    }
}

void TimedScreenshot::finishBatch(const QString &message, bool warning)
{
    const auto directory = batch->saved ? batch->directory : QString{};
    if (!batch->saved && !batch->directory.isEmpty())
        QDir().rmdir(batch->directory);
    const auto summary = QString("%1 · 已保存 %2 张").arg(message).arg(batch->saved);
    batch.reset();
    if (completed)
        completed(summary, directory, warning);
}
