#include "ui/panelstyle.h"
#include "system/systemcharts.h"
#include "system/systeminfopage.h"
#include "system/systemsampler.h"
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

static void check(bool condition, const char *message)
{
    if (!condition)
    {
        fprintf(stderr, "FAIL %s\n", message);
        std::exit(1);
    }
}

static void waitFor(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

// A constant reading must stay painted at the left edge when the history rolls
// over, even if the new sample arrives slightly later than the nominal tick.
static void checkScrollingEdge()
{
    using SystemCharts::Signal;
    for (Signal signal : {Signal::Memory, Signal::Cpu, Signal::Gpu})
    {
        SystemCharts::Sparkline chart(signal);
        chart.resize(305, 64);
        for (int second = 0; second <= 30; ++second)
            chart.append(50, second * 1000);
        const QRect edge(3, 4, 12, 56);
        const auto reference = chart.grab(edge).toImage();
        qint64 now = 30000;
        for (int step : {1000, 1017, 984, 2350})
        {
            now += step;
            chart.append(50, now);
            for (double progress : {0., .25, .5, .75, 1.})
            {
                chart.setProgress(progress);
                check(chart.grab(edge).toImage() == reference, "constant trend flashed at rolling left edge");
            }
        }
        chart.append(50, now + 35000);
        chart.setProgress(1);
        check(chart.grab(edge).toImage() != reference, "stale history reappeared after a sampling gap");
    }
}

// Bracket the OS observations with app samples so traffic in either direction
// must be visible to the sampler. Quiet and disconnected machines are valid.
static void checkNetworkSampling()
{
    SystemSampler sampler;
    const auto initial = sampler.read();
    check(initial.download < 0 && initial.upload < 0, "first network sample needs a baseline");
    MIB_IF_TABLE2 *before = nullptr;
    if (GetIfTable2(&before) != NO_ERROR)
        return;
    QThread::msleep(1000);
    bool received = false, sent = false;
    for (ULONG i = 0; i < before->NumEntries; ++i)
    {
        const auto &old = before->Table[i];
        if (old.OperStatus != IfOperStatusUp || !old.InterfaceAndOperStatusFlags.HardwareInterface ||
            old.InterfaceAndOperStatusFlags.FilterInterface)
            continue;
        MIB_IF_ROW2 current{};
        current.InterfaceLuid = old.InterfaceLuid;
        if (GetIfEntry2(&current) != NO_ERROR || current.OperStatus != IfOperStatusUp ||
            current.InOctets < old.InOctets || current.OutOctets < old.OutOctets)
            continue;
        received |= current.InOctets > old.InOctets;
        sent |= current.OutOctets > old.OutOctets;
    }
    FreeMibTable(before);
    const auto sample = sampler.read();
    check(!received || sample.download > 0, "Windows received bytes must yield nonzero download");
    check(!sent || sample.upload > 0, "Windows sent bytes must yield nonzero upload");
}

static bool running(SystemInfoPage *page)
{
    for (auto *thread : page->findChildren<QThread *>())
        if (thread->isRunning())
            return true;
    return false;
}

static void expectSampler(SystemInfoPage *page, bool expected)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (running(page) != expected && elapsed.elapsed() < 10000)
        waitFor(40);
    check(running(page) == expected, "sampling thread lifecycle");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    checkScrollingEdge();
    checkNetworkSampling();
    app.setStyle("Fusion");
    QStackedWidget window;
    window.setObjectName("panel");
    PanelStyle::roundWindow(window, 19);
    constexpr int margin = PanelStyle::panelShadowMargin;
    window.setContentsMargins(margin, margin, margin, margin);
    window.resize(948, 714);
    auto *home = new QWidget;
    window.addWidget(home);
    auto *page = new SystemInfoPage(&window);
    window.addWidget(page);
    PanelStyle::setTheme(false);
    window.setStyleSheet(PanelStyle::stylesheet());
    window.show();
    expectSampler(page, false);
    QList<qint64> deliveries;
    QElapsedTimer cadence;
    cadence.start();
    page->sampleReady = [&](const SystemSample &) { deliveries.append(cadence.elapsed()); };
    page->setSamplingEnabled(true);
    expectSampler(page, true);
    window.setCurrentWidget(page);
    expectSampler(page, true);
    auto *chartAnimation = page->findChild<QVariantAnimation *>(QString(), Qt::FindDirectChildrenOnly);
    check(chartAnimation, "shared chart animation");
    int intermediateFrames = 0;
    QObject::connect(chartAnimation, &QVariantAnimation::valueChanged, page, [&](const QVariant &v) {
        if (v.toDouble() > 0 && v.toDouble() < 1)
            ++intermediateFrames;
    });
    waitFor(6500);
    check(deliveries.size() >= 4, "one-second samples delivered");
    const auto mean = (deliveries.last() - deliveries.first()) / double(deliveries.size() - 1);
    check(mean > 790 && mean < 1240, "one-second average interval");
    check(PanelStyle::motionEnabled() ? intermediateFrames > 2 : intermediateFrames == 0, "chart motion preference");
    const auto cards = page->findChildren<QFrame *>("whiteCard");
    check(cards.size() == 5, "three resources, history and network cards");
    auto checkNetworkLayout = [&] {
        const auto labels = cards[4]->findChildren<QLabel *>("speedValue");
        check(labels.size() == 2, "two network readings");
        for (auto *value : labels)
        {
            const QString direction = value->accessibleName().left(2);
            QWidget *chart = nullptr;
            for (auto *child : cards[4]->findChildren<QWidget *>())
                if (child->accessibleName() == direction + "最近一分钟速度趋势")
                    chart = child;
            check(chart && chart->x() > value->geometry().right() &&
                      chart->geometry().right() == cards[4]->layout()->contentsRect().right(),
                  "network chart beside its reading extends to the right inset");
        }
    };
    checkNetworkLayout();
    auto values = page->findChildren<QLabel *>("metricValue");
    check(values.size() == 3, "three resource readings");
    for (auto *value : values)
    {
        qInfo().noquote() << value->accessibleName() << value->accessibleDescription();
        check(value->accessibleDescription().endsWith('%') ||
                  (value->accessibleName() == "GPU占用" && value->accessibleDescription() == "暂不可用"),
              "real sample or explicit missing GPU counter");
    }
    check(cards[0]->y() == cards[1]->y() && cards[1]->y() == cards[2]->y() &&
          cards[3]->y() > cards[0]->geometry().bottom() && cards[4]->y() > cards[3]->geometry().bottom(),
          "resource cards share a row above two full-width trend cards");
    auto *body = page->widget();
    check(body->height() - cards[4]->geometry().bottom() - 1 == body->layout()->contentsMargins().bottom(),
          "trend cards reach the bottom page margin");
    auto *card = cards.front();
    const QRect resting = card->geometry();
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(card, &leave);
    waitFor(200);
    const QRect strip(resting.x() + 25, resting.bottom() + 1, 40, 5);
    const auto idleShadow = body->grab(strip).toImage();
    QEnterEvent enter(QPointF(12, 12), QPointF(12, 12), card->mapToGlobal(QPointF(12, 12)));
    QApplication::sendEvent(card, &enter);
    waitFor(50);
    auto movingShadow = body->grab(strip).toImage();
    waitFor(220);
    const auto hoverShadow = body->grab(strip).toImage();
    check(card->geometry() == resting && idleShadow != hoverShadow, "hover changes shadow without shifting card");
    if (PanelStyle::motionEnabled())
        check(movingShadow != idleShadow && movingShadow != hoverShadow, "hover has an intermediate frame");
    QApplication::sendEvent(card, &leave);
    auto surface = window.grab().toImage();
    const QPoint sample = card->mapTo(&window, QPoint(card->width() - 28, card->height() - 8));
    const auto alpha = [](const QImage &image, QPoint point) {
        return image.pixelColor(point * image.devicePixelRatio()).alpha();
    };
    const int mid = window.width() / 2;
    const int shadow = alpha(surface, QPoint(mid, margin - 5));
    check(shadow > 0 && shadow < 255, "window retains its exterior shadow");
    check(alpha(surface, QPoint(mid, margin + 8)) == 255 && alpha(surface, sample) == 255,
          "window interior and cards block the desktop");
    if (argc > 1)
        surface.save(QString::fromLocal8Bit(argv[1]) + "-light.png");
    for (auto theme : {PanelStyle::Theme::Qinglan, PanelStyle::Theme::Jigui})
    {
        PanelStyle::setTheme(true, theme);
        PanelStyle::setThemeOpacity(theme == PanelStyle::Theme::Qinglan ? 65 : 75);
        window.setStyleSheet(PanelStyle::stylesheet());
        const auto translucentRim = window.grab().toImage();
        check(alpha(translucentRim, QPoint(mid, margin + 1)) < 255 &&
                  alpha(translucentRim, QPoint(mid, margin + 8)) == 255 && alpha(translucentRim, sample) == 255,
              "custom transparency stays on the rim");
        PanelStyle::setThemeOpacity(100);
        check(alpha(window.grab().toImage(), QPoint(mid, margin + 1)) == 255,
              "opacity control changes the rim");
    }
    PanelStyle::setTheme(false);
    window.setStyleSheet(PanelStyle::stylesheet());
    check(!page->findChild<QPushButton *>(), "no pause button");
    auto *session = page->findChild<QThread *>();
    const QString cached = values[0]->text();
    window.setCurrentWidget(home);
    window.setCurrentWidget(page);
    check(values[0]->text() == cached && page->findChild<QThread *>() == session && session->isRunning(),
          "navigation preserves the readings and the sampling session");
    page->setSamplingEnabled(false);
    expectSampler(page, false);
    const auto stoppedCount = deliveries.size();
    waitFor(1150);
    check(stoppedCount == deliveries.size(), "no deliveries while disabled");
    window.setCurrentWidget(home);
    window.setCurrentWidget(page);
    expectSampler(page, false);
    page->setSamplingEnabled(true);
    expectSampler(page, true);
    window.showMinimized();
    expectSampler(page, true);
    window.showNormal();
    expectSampler(page, true);
    window.hide();
    expectSampler(page, true);
    window.show();
    expectSampler(page, true);
    window.resize(510, 400);
    PanelStyle::setTheme(true);
    window.setStyleSheet(PanelStyle::stylesheet());
    waitFor(150);
    check(cards[1]->x() == cards[2]->x() && cards[2]->y() > cards[1]->y(), "narrow layout");
    checkNetworkLayout();
    check(page->verticalScrollBar()->maximum() > 0, "narrow layout scrolls");
    if (argc > 1)
        window.grab().save(QString::fromLocal8Bit(argv[1]) + "-dark.png");
    for (int i = 0; i < 10; ++i)
    {
        window.setCurrentWidget(home);
        window.setCurrentWidget(page);
    }
    window.setCurrentWidget(home);
    expectSampler(page, true);
    qInfo("SystemInfoTests passed");
}

