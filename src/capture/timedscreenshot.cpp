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

void addTimedScreenshotDefaults(QVBoxLayout &modeLayout, QVBoxLayout &delayLayout,
                                QVBoxLayout &burstLayout, QSettings &settings)
{
    const auto saved = timedScreenshotDefaults(settings);
    auto addForm = [](QVBoxLayout &layout) {
        auto *form = new QFormLayout;
        form->setContentsMargins(0, 0, 0, 0);
        form->setSpacing(PanelStyle::controlGap);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        layout.addLayout(form);
        return form;
    };
    auto *mode = PanelStyle::choiceBox();
    mode->setAccessibleName("定时截图默认方式");
    mode->addItems({"连续截图", "延时截图"});
    mode->setCurrentIndex(saved.mode);
    addForm(modeLayout)->addRow("定时截图默认方式", mode);
    QObject::connect(mode, &QComboBox::currentIndexChanged, mode, [&settings](int index) {
        settings.setValue(modeKey, index);
    });
    auto addNumber = [&](QFormLayout &form, const QString &label, const QString &unit,
                         NumberSetting setting, int value) {
        auto *field = new QSpinBox;
        field->setAccessibleName(label);
        field->setRange(setting.minimum, setting.maximum);
        field->setSuffix(unit);
        field->setKeyboardTracking(false);
        field->setButtonSymbols(QAbstractSpinBox::NoButtons);
        field->setValue(value);
        form.addRow(label, field);
        QObject::connect(field, &QSpinBox::valueChanged, field, [&settings, setting](int value) {
            settings.setValue(setting.key, value);
        });
    };
    auto *burst = addForm(burstLayout);
    addNumber(*burst, "截图间隔", " 秒", intervalSetting, saved.intervalSeconds);
    addNumber(*burst, "截图次数", " 张", countSetting, saved.count);
    addNumber(*addForm(delayLayout), "延时时间", " 秒", delaySetting, saved.delaySeconds);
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
