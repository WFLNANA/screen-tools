#include "ui/panelstyle.h"
#include "system/systemcharts.h"
#include "system/monitorview.h"
#include "system/monitorlayout.h"
#include "system/monitoreditor.h"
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

static void checkWidgetStyles()
{
    Monitor::View view;
    SystemSample sample;
    sample.warmingUp = false;
    sample.cpu = 0;
    sample.gpu = 100;
    sample.download = 1000.1 * 1024 * 1024;
    sample.driveFree = 5000000;
    sample.driveTotal = 9000000;
    sample.temperature = 76;
    view.append(sample, 1000);
    check(view.value(Monitor::Cpu) == "0%" && view.value(Monitor::Gpu) == "100%" &&
              view.value(Monitor::Battery) == "—" && view.value(Monitor::Temperature).contains("76"),
          "missing sensor is distinct from zero");
    Monitor::Options o;
    o.items.clear();
    o.text = QColor("#f5ffff");
    o.surface = QColor("#132732");
    o.accent = QColor("#1765da");
    o.inks[Monitor::Gpu] = QColor("#ffe682");
    for (int i = 0; i < Monitor::Count; ++i)
        o.items.append(Monitor::Metric(i));
    auto defaults = Monitor::loadLayout();
    check(defaults.widgets.size() == 1, "one initial widget");
    defaults.active().options = o;
    Monitor::saveLayout(defaults);
    check(!QSettings().contains("monitor/desktop/pos") && !QSettings().contains("monitor/desktop/style"),
          "only the widget collection is saved");
    const auto restored = Monitor::loadLayout().active().options;
    const auto c = Monitor::colors(restored);
    check(restored.items == o.items && c.text == o.text && c.surface == o.surface && c.inks[Monitor::Cpu] == o.accent &&
              c.inks[Monitor::Gpu] == o.inks[Monitor::Gpu],
          "color overrides and metric order round trip");
    for (int count : {24, 11, 7, 5, 2, 1})
    {
        o.items.resize(count);
        for (int i = 0; i < Monitor::styleNames.size(); ++i)
        {
            const auto size = view.extent(o, i);
            QImage image(size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            view.paint(painter, o, i);
            painter.end();
            check(image.pixelColor(22, 22).alpha() > 0, "all styles render with different selection counts");
        }
    }
    for (int palette = 0; palette < Monitor::paletteNames.size(); ++palette)
    {
        Monitor::Options options;
        options.palette = palette;
        const auto inks = Monitor::colors(options).inks;
        check(inks[Monitor::Dedicated] != inks[Monitor::Power] &&
                  inks[Monitor::Dedicated] != inks[Monitor::Temperature] &&
                  inks[Monitor::Power] != inks[Monitor::Temperature],
              "distinct game series in each palette");
    }
    auto previous = Monitor::loadLayout();
    check(previous.widgets.size() == 1 && previous.active().options.items == restored.items,
          "active widget round trip");
    previous.active().options = Monitor::Options{};
    auto offline = previous.active();
    offline.id = "offline-widget";
    offline.screen = "disconnected";
    previous.widgets << offline;
    const auto fallback = previous.forConnectedScreens(view);
    check(fallback.widgets.last().screen == previous.active().screen &&
              !fallback.active().bounds(view).intersects(fallback.widgets.last().bounds(view)) &&
              previous.widgets.last().screen == "disconnected",
          "offline display fallback preserves original layout");
    QSettings().remove("monitor/desktop");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir storage;
    check(storage.isValid(), "isolated desktop preferences");
    app.setOrganizationName("DeskToolsTests");
    app.setApplicationName("SystemInfoTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, storage.path());
    checkWidgetStyles();
    checkScrollingEdge();
    checkNetworkSampling();
    {
        SystemSampler sampler;
        using Mode = SystemSampler::Mode;
        const auto base = sampler.read(Mode::Basic);
        check(base.gpuPending && base.cpuName.isEmpty() && base.uptime < 0, "lightweight startup sampling");
        check(sampler.read(Mode::Graphics).gpuPending, "first GPU reading needs a baseline");
        const auto details = sampler.read(Mode::Desktop);
        check(!details.gpuPending && details.uptime >= 0 && !details.gpuSensorsRequested, "desktop counter demand");
        const auto idle = sampler.read(Mode::Basic);
        check(idle.gpuPending && idle.diskRead < 0 && idle.gpuDedicated < 0, "release extended counters");
    }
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
    bool sensorRequest = false;
    page->sampleReady = [&](const SystemSample &sample) {
        deliveries.append(cadence.elapsed());
        sensorRequest = sample.gpuSensorsRequested;
        if (!sensorRequest)
            check(sample.sensorName.isEmpty() && sample.temperature < 0 && sample.watts < 0 && sample.fan < 0 &&
                      sample.gpuMHz < 0, "disabled GPU sensors leave no stale readings");
    };
    auto expectSensors = [&](bool requested, const char *message) {
        const auto previous = deliveries.size();
        QElapsedTimer timeout;
        timeout.start();
        while ((deliveries.size() == previous || sensorRequest != requested) && timeout.elapsed() < 5000)
            waitFor(40);
        check(deliveries.size() > previous && sensorRequest == requested, message);
    };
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
    check(!sensorRequest, "standard GPU utilization does not require NVIDIA sensors");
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
    for (auto theme : {PanelStyle::Theme::Frost, PanelStyle::Theme::Qinglan, PanelStyle::Theme::Jigui})
    {
        PanelStyle::setTheme(true, theme);
        PanelStyle::setThemeOpacity(theme == PanelStyle::Theme::Qinglan ? 65 : 75);
        window.setStyleSheet(PanelStyle::stylesheet());
        const auto translucentRim = window.grab().toImage();
        check(alpha(translucentRim, QPoint(mid, margin + 1)) < 255 &&
                  alpha(translucentRim, QPoint(mid, margin + 8)) == 255 && alpha(translucentRim, sample) == 255,
              "custom transparency stays on the rim");
        PanelStyle::setThemeOpacity(100);
        check(alpha(window.grab().toImage(), QPoint(mid, margin + 1)) == 255, "opacity control changes the rim");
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
    auto *toggle = page->findChild<QCheckBox *>("desktopSwitch");
    auto *style = page->findChild<QComboBox *>("desktopStyle");
    QWidget *desktop = nullptr;
    for (auto *w : QApplication::topLevelWidgets())
        if (w->objectName() == "desktopMetrics")
            desktop = w;
    check(toggle && style && desktop && !desktop->isVisible(), "desktop display opt-in");
    toggle->click();
    window.hide();
    check(style->count() == Monitor::styleNames.size(), "all styles in the launcher");
    auto capture = [&](QWidget *w, const QString &name) {
        if (argc > 1)
            check(w->grab().save(QString::fromLocal8Bit(argv[1]) + "-" + name + ".png"), "save preview");
    };
    if (argc > 1 && qEnvironmentVariableIsSet("DESKTOOLS_FULL_HISTORY"))
        waitFor(25000);
    for (int i = 0; i < style->count(); ++i)
    {
        style->setCurrentIndex(i);
        waitFor(100);
        check(desktop->isVisible() && desktop->accessibleName().contains("GPU") &&
                  desktop->accessibleName().contains("上传"),
              "independent desktop modes");
        if (i < 3)
            check(desktop->height() == QList<int>{44, 148, 156}.at(i), "original dimensions");
        check(Monitor::loadLayout().active().style == i, "mode persisted");
        capture(desktop, QString("mode%1").arg(i));
    }
    window.show();
    const auto at = desktop->screen()->availableGeometry().topLeft() + QPoint(7, 8);
    auto drag = [&](QPoint target) {
        QPointF local(desktop->rect().center());
        QMouseEvent press(QEvent::MouseButtonPress, local, desktop->mapToGlobal(local), Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(desktop, &press);
        QMouseEvent move(QEvent::MouseMove, local, target + local, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(desktop, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, local, target + local, Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        QApplication::sendEvent(desktop, &release);
    };
    drag(at);
    check(desktop->pos() == desktop->screen()->availableGeometry().topLeft(), "work area edge snap");
    auto find = [](QWidget *root, const QString &name) -> QAbstractButton * {
        for (auto *b : root->findChildren<QAbstractButton *>())
            if (b->accessibleName() == name || b->text() == name)
                return b;
        fprintf(stderr, "missing %s\n", qPrintable(name));
        std::exit(1);
    };
    auto *custom = find(page, "自定义桌面监控");
    check(!sensorRequest, "basic desktop metrics do not need NVIDIA sensors");
    QTimer::singleShot(180, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog && dialog->objectName() == "monitorEditor", "desktop editor opens");
        auto *tabs = dialog->findChild<QTabBar *>();
        dialog->findChild<QComboBox *>("monitorStyle")->setCurrentIndex(Monitor::Orbit);
        waitFor(80);
        capture(dialog, "metrics");
        tabs->setCurrentIndex(Monitor::HardwarePage);
        expectSensors(true, "hardware editor requests GPU sensor readings");
        waitFor(80);
        capture(dialog, "hardware");
        tabs->setCurrentIndex(Monitor::PalettePage);
        find(dialog, "深海")->click();
        dialog->findChild<QComboBox *>("monitorStyle")->setCurrentIndex(Monitor::Orbit);
        for (auto *slider : dialog->findChildren<QSlider *>())
        {
            if (slider->accessibleName() == "大小")
                slider->setValue(125);
            if (slider->accessibleName() == "整体不透明度")
                slider->setValue(75);
            if (slider->accessibleName() == "背景不透明度")
                slider->setValue(88);
        }
        find(dialog, "鼠标穿透")->click();
        find(dialog, "贴边吸附")->click();
        waitFor(80);
        capture(dialog, "colors");
        tabs->setCurrentIndex(0);
        find(dialog, "游戏")->click();
        find(dialog, "CPU")->click();
        find(dialog, "磁盘读取")->click();
        find(dialog, "保存设置")->click();
    });
    custom->click();
    expectSensors(true, "temperature widget keeps GPU sensors active after editor closes");
    toggle->click();
    expectSensors(false, "hidden temperature widget releases GPU sensors");
    toggle->click();
    expectSensors(true, "showing the widget restarts GPU sensor readings");
    waitFor(100);
    auto restored = Monitor::loadLayout().active().options;
    check(restored.through && !restored.snap && restored.scale == 125 && restored.opacity == 75 &&
              restored.backgroundOpacity == 88 && restored.palette == 1 && restored.items.first() == Monitor::Gpu &&
              restored.items.last() == Monitor::Read,
          "all preferences persist");
    check(style->currentIndex() == Monitor::Orbit && desktop->isVisible() &&
              !desktop->accessibleName().contains("CPU") && desktop->accessibleName().contains("GPU 温度") &&
              qAbs(desktop->windowOpacity() - .75) < .01 && desktop->width() == qRound(342 * 1.25),
          "editor applied");
    capture(desktop, "custom");
    auto transparent = [&] {
        return desktop->windowFlags().testFlag(Qt::WindowTransparentForInput) &&
               (GetWindowLongPtrW(reinterpret_cast<HWND>(desktop->winId()), GWL_EXSTYLE) & WS_EX_TRANSPARENT);
    };
    check(transparent(), "real Win32 click-through window");
    auto *unlock = find(page, "解除鼠标穿透");
    check(unlock->isVisible(), "escape for click-through");
    unlock->click();
    check(!transparent() && !Monitor::loadLayout().active().options.through && desktop->isVisible() &&
              !(GetWindowLongPtrW(reinterpret_cast<HWND>(desktop->winId()), GWL_EXSTYLE) & WS_EX_TRANSPARENT),
          "restore native mouse input");
    drag(at);
    check(desktop->pos() == at, "allow positioning near edge without snap");
    QTimer::singleShot(150, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog && dialog->findChild<QTabBar *>()->currentIndex() == Monitor::HardwarePage,
              "hardware shortcut opens hardware");
        find(dialog, "恢复默认")->click();
        dialog->reject();
    });
    find(page, "硬件信息")->click();
    check(Monitor::loadLayout().active().options.scale == 125 && style->currentIndex() == Monitor::Orbit, "discard edits");
    QTimer::singleShot(150, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog, "open editor again");
        find(dialog, "恢复默认")->click();
        find(dialog, "网络")->click();
        find(dialog, "上传")->click();
        find(dialog, "下载")->click();
        find(dialog, "保存设置")->click();
    });
    custom->click();
    check(Monitor::loadLayout().active().options.items == QList<Monitor::Metric>{Monitor::Down}, "keep one metric");
    expectSensors(false, "network-only widget releases GPU sensors");
    QTimer::singleShot(180, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog, "resize editor");
        for (auto *b : dialog->findChildren<QPushButton *>("metricChoice"))
            if (b->isVisible() && !b->isChecked() && b->accessibleName().size() > 0)
                b->click();
        dialog->findChild<QComboBox *>("monitorStyle")->setCurrentIndex(Monitor::Tiles);
        for (auto *slider : dialog->findChildren<QSlider *>())
            if (slider->accessibleName() == "大小")
                slider->setValue(200);
        dialog->resize(800, 520);
        waitFor(90);
        capture(dialog, "small-editor");
        find(dialog, "保存设置")->click();
    });
    custom->click();
    check(Monitor::loadLayout().active().options.items.size() == Monitor::Count &&
              desktop->screen()->availableGeometry().contains(desktop->geometry()),
          "all metrics fit work area");
    QTimer::singleShot(180, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        find(dialog, "恢复默认")->click();
        find(dialog, "游戏")->click();
        dialog->findChild<QComboBox *>("monitorStyle")->setCurrentIndex(Monitor::Tiles);
        for (auto *slider : dialog->findChildren<QSlider *>())
            if (slider->accessibleName() == "大小")
                slider->setValue(65);
        dialog->findChild<QTabBar *>()->setCurrentIndex(Monitor::PalettePage);
        find(dialog, "深海")->click();
        find(dialog, "保存设置")->click();
    });
    custom->click();
    check(Monitor::loadLayout().active().options.scale == 65 && desktop->width() == qRound(440 * .65), "minimum scale");
    capture(desktop, "mini");
    PanelStyle::setTheme(true);
    window.setStyleSheet(PanelStyle::stylesheet());
    QTimer::singleShot(180, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        capture(dialog, "editor-dark");
        dialog->reject();
    });
    custom->click();
    PanelStyle::setTheme(false);
    window.setStyleSheet(PanelStyle::stylesheet());
    // Changes in the editor must reach the actual tool windows before Save.
    auto tiles = [] {
        QList<QWidget *> visible;
        for (auto *w : QApplication::topLevelWidgets())
            if (w->objectName() == "desktopMetrics" && w->isVisible())
                visible << w;
        return visible;
    };
    const auto initialRect = desktop->geometry();
    const auto initialId = desktop->property("widgetId").toString();
    const auto screens = QGuiApplication::screens();
    auto setName = [&](QDialog *editor, const QString &action, QString name) {
        QTimer::singleShot(70, [name] {
            auto *input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            check(input, "name prompt");
            input->setTextValue(name);
            input->accept();
        });
        find(editor, action)->click();
    };
    QTimer::singleShot(150, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        auto *list = dialog->findChild<QListWidget *>();
        auto *mode = dialog->findChild<QComboBox *>("monitorStyle");
        auto *display = dialog->findChild<QComboBox *>("monitorScreen");
        auto *order = dialog->findChild<QTabBar *>("metricOrder");
        check(list && mode && display && order && list->count() == 1, "widget management controls");
        setName(dialog, "改名", "游戏性能");
        find(dialog, "新增挂件")->click();
        check(list->count() == 2 && tiles().size() == 2, "second independent window");
        auto other = tiles();
        other.removeAll(desktop);
        auto *second = other.first();
        setName(dialog, "改名", "网络速率");
        find(dialog, "网络")->click();
        mode->setCurrentIndex(Monitor::Segments);
        for (auto *s : dialog->findChildren<QSlider *>())
            if (s->accessibleName() == "整体不透明度")
                s->setValue(80);
        order->moveTab(1, 0);
        check(second->accessibleName().startsWith("上传") && second->height() == 90 &&
                  qAbs(second->windowOpacity() - .8) < .01,
              "live metric drag, style and opacity");
        check(desktop->geometry() == initialRect && desktop->accessibleName().contains("GPU 温度") &&
                  desktop->windowOpacity() == 1.,
              "first window remains independent");
        auto *tabs = dialog->findChild<QTabBar *>();
        tabs->setCurrentIndex(Monitor::PalettePage);
        auto pixel = [](QWidget *widget) {
            const auto image = widget->grab().toImage();
            return image.pixelColor(image.width() / 4, image.height() / 2);
        };
        const auto original = pixel(second);
        const QColor chosen("#b92675");
        for (bool accept : {false, true})
        {
            QTimer::singleShot(70, [&] {
                auto *picker = qobject_cast<QColorDialog *>(QApplication::activeModalWidget());
                check(picker, "color picker opens");
                picker->setCurrentColor(chosen);
                auto color = pixel(second);
                check(color.red() > 140 && color.green() < 80 && color != original, "live color before confirmation");
                if (accept)
                    picker->accept();
                else
                    picker->reject();
            });
            find(dialog, "背景颜色")->click();
            check((pixel(second) != original) == accept, "apply or revert color preview");
        }
        tabs->setCurrentIndex(0);
        check(display->count() == screens.size(), "all connected displays");
        if (screens.size() > 1)
        {
            display->setCurrentIndex(1);
            waitFor(100);
            check(screens.at(1)->availableGeometry().contains(second->geometry()), "move to second display");
        }
        find(dialog, "复制")->click();
        check(tiles().size() == 3, "duplicate widget");
        setName(dialog, "改名", "磁盘状态");
        find(dialog, "存储")->click();
        mode->setCurrentIndex(Monitor::Trends);
        find(dialog, "显示此挂件")->click();
        check(tiles().size() == 2, "hide one");
        find(dialog, "显示此挂件")->click();
        check(tiles().size() == 3, "show one");
        check(list->model()->moveRow({}, 2, {}, 1), "internal widget reorder");
        find(dialog, "按序竖排")->click();
        waitFor(70);
        check(list->currentRow() == 1 && second->y() > screens.at(display->currentIndex())->availableGeometry().top(),
              "widget order reflected in arrangement");
        const int beforeMove = second->y();
        check(list->model()->moveRow({}, 2, {}, 1), "reorder after arranging");
        check(second->y() < beforeMove, "live reorder on the selected screen");
        check(list->model()->moveRow({}, 1, {}, 3), "restore order");
        list->setCurrentRow(0);
        check(mode->currentIndex() == Monitor::Tiles, "switching widgets restores independent options");
        setName(dialog, "保存方案", "双屏工作台");
        auto profiles = Monitor::loadProfiles();
        check(profiles.size() == 1 && profiles.first().widgets.size() == 3, "saved layout snapshot");
        capture(dialog, "multi");
        auto *tabsGallery = dialog->findChild<QTabBar *>();
        tabsGallery->setCurrentIndex(Monitor::StylesPage);
        find(dialog, "叠层曲线")->click();
        waitFor(100);
        capture(dialog, "multi-styles");
        find(dialog, "数据磁贴")->click();
        tabsGallery->setCurrentIndex(Monitor::MetricsPage);
        find(dialog, "删除")->click();
        check(tiles().size() == 2, "remove preview");
        find(dialog, "载入")->click();
        check(tiles().size() == 3 && desktop->isVisible(), "restore snapshot");
        find(dialog, "保存设置")->click();
    });
    custom->click();
    check(tiles().size() == 3, "live widgets persist after dialog");
    auto *quick = page->findChild<QComboBox *>("desktopTarget");
    check(quick && quick->count() == 3 && quick->isVisible(), "main selector");
    quick->setCurrentIndex(2);
    check(style->currentIndex() == Monitor::Segments, "main style follows target");
    quick->setCurrentIndex(0);
    capture(&window, "multi-page");
    const auto saved = Monitor::loadLayout();
    check(saved.widgets.size() == 3 && saved.widgets.first().id == initialId &&
              saved.widgets.at(1).name == "磁盘状态" && saved.widgets.at(2).options.items.first() == Monitor::Up &&
              saved.widgets.at(2).options.opacity == 80 && saved.widgets.at(2).options.surface == QColor("#b92675") &&
              !saved.widgets.first().options.surface.isValid() &&
              saved.arrangements.contains(saved.widgets.at(2).screen) &&
              !saved.arrangements.value(saved.widgets.at(2).screen) &&
              saved.widgets.at(2).screen == Monitor::screenKey(screens.at(screens.size() > 1 ? 1 : 0)),
          "order, screen and independent settings persisted");
    // On a single monitor the vertical arrangement above also moved the first
    // tile. Cancel should restore the committed layout, including that move.
    const QRect committedRect = saved.widgets.first().bounds(Monitor::View{});
    check(desktop->geometry() == committedRect, "saved arrangement matches live position");
    QTimer::singleShot(150, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        auto *mode = dialog->findChild<QComboBox *>("monitorStyle");
        mode->setCurrentIndex(Monitor::Strip);
        check(desktop->height() != committedRect.height(), "style changes before saving");
        find(dialog, "新增挂件")->click();
        check(tiles().size() == 4, "temporary widget");
        dialog->reject();
    });
    custom->click();
    waitFor(80);
    check(tiles().size() == 3 && desktop->geometry() == committedRect, "cancel restores layout and appearance");
    toggle->click();
    check(tiles().isEmpty(), "hide all widgets");
    QTimer::singleShot(100, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog && tiles().size() == 3, "preview while hidden");
        find(dialog, "按序横排")->click();
        dialog->reject();
    });
    custom->click();
    check(tiles().isEmpty() && !toggle->isChecked(), "cancel restores hidden state");
    toggle->click();
    page->setSamplingEnabled(false);
    check(tiles().isEmpty(), "master switch hides entire layout");
    page->setSamplingEnabled(true);
    check(tiles().size() == 3, "master switch restores entire layout");
    QTimer::singleShot(140, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        auto *list = dialog->findChild<QListWidget *>();
        for (int i = 2; i > 0; --i)
        {
            list->setCurrentRow(i);
            find(dialog, "删除")->click();
        }
        find(dialog, "保存设置")->click();
    });
    custom->click();
    check(tiles().size() == 1 && desktop->isVisible(), "saved deletion keeps remaining window");

    auto resizeTile = [&](QPoint local, QPoint delta, std::function<void()> during) {
        auto point = desktop->mapToGlobal(local);
        QMouseEvent press(QEvent::MouseButtonPress, local, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(desktop, &press);
        point += delta;
        QMouseEvent move(QEvent::MouseMove, desktop->mapFromGlobal(point), point, Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QApplication::sendEvent(desktop, &move);
        during();
        QMouseEvent release(QEvent::MouseButtonRelease, desktop->mapFromGlobal(point), point, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(desktop, &release);
    };
    resizeTile(desktop->rect().bottomRight() - QPoint(5, 5), QPoint(154, 70),
               [&] { check(desktop->size() == QSize(440, 200), "resize during corner drag"); });
    check(Monitor::loadLayout().active().options.scale == 100, "save corner resize");
    resizeTile({439, 100}, {-44, 0}, [&] { check(desktop->size() == QSize(396, 180), "right edge resize"); });
    check(Monitor::loadLayout().active().options.scale == 90, "save edge resize");

    QTimer::singleShot(140, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        auto *tabs = dialog->findChild<QTabBar *>();
        auto *family = dialog->findChild<QComboBox *>("monitorFont");
        auto *mode = dialog->findChild<QComboBox *>("monitorStyle");
        auto slider = [&](QString name) -> QSlider * {
            for (auto *s : dialog->findChildren<QSlider *>())
                if (s->accessibleName() == name)
                    return s;
            std::exit(1);
        };
        tabs->setCurrentIndex(Monitor::AppearancePage);
        check(family && family->count() > 1, "installed fonts");
        resizeTile({395, 90}, {44, 0}, [&] { check(slider("大小")->value() == 100, "live editor follows drag"); });
        mode->setCurrentIndex(Monitor::Dial);
        const auto original = desktop->grab().toImage();
        family->setCurrentIndex(qMax(1, family->findData("Consolas")));
        check(original != desktop->grab().toImage(), "live font change");
        const auto initial = desktop->size();
        slider("基础字号")->setValue(19);
        check(desktop->width() > initial.width(), "larger type gets room");
        const auto beforeSpacing = desktop->width();
        slider("指标间距")->setValue(8);
        check(desktop->width() > beforeSpacing, "live spacing");
        slider("圆角")->setValue(0);
        check(desktop->grab().toImage().pixelColor(3, 3).alpha() > 220, "square corner");
        slider("圆角")->setValue(26);
        check(desktop->grab().toImage().pixelColor(3, 3).alpha() < 20, "rounded corner");
        slider("边框宽度")->setValue(0);
        slider("背景不透明度")->setValue(0);
        auto noBorder = desktop->grab().toImage();
        check(noBorder.pixelColor(noBorder.width() / 2, 1).alpha() < 10, "transparent borderless panel");
        slider("背景不透明度")->setValue(100);
        slider("边框宽度")->setValue(3);
        QTimer::singleShot(60, [] {
            auto *picker = qobject_cast<QColorDialog *>(QApplication::activeModalWidget());
            check(picker, "border color picker");
            picker->setCurrentColor(QColor("#50bada"));
            picker->accept();
        });
        find(dialog, "边框颜色")->click();
        const auto frame = desktop->grab().toImage();
        check(frame.pixelColor(frame.width() / 2, 1).blue() > 190, "border ink");
        find(dialog, "背景模糊")->click();
        setName(dialog, "保存方案", "仪表台");
        waitFor(1150);
        capture(dialog, "appearance");
        tabs->setCurrentIndex(Monitor::StylesPage);
        find(dialog, "叠层曲线")->click();
        check(mode->currentIndex() == Monitor::Layers && desktop->width() != initial.width(),
              "style gallery changes desktop");
        waitFor(100);
        capture(dialog, "gallery");
        find(dialog, "精密指针")->click();
        tabs->setCurrentIndex(Monitor::AppearancePage);
        auto profile = Monitor::loadProfiles().value("仪表台").active().options;
        check(profile.fontFamily == family->currentData().toString() && profile.fontSize == 19 &&
                  profile.spacing == 8 && profile.borderWidth == 3 && profile.border == QColor("#50bada") &&
                  profile.radius == 26 && profile.blur,
              "appearance stored in profile");
        find(dialog, "重置外观")->click();
        check(slider("基础字号")->value() == 16 && !find(dialog, "背景模糊")->isChecked() && desktop->mask().isEmpty(),
              "reset only appearance");
        find(dialog, "载入")->click();
        check(slider("基础字号")->value() == 19 && find(dialog, "背景模糊")->isChecked(), "restore appearance live");
        find(dialog, "保存设置")->click();
    });
    custom->click();
    check(Monitor::loadLayout().active().options.blur, "blur preference persists");
    auto beforeResize = desktop->geometry();
    QTimer::singleShot(130, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        resizeTile({desktop->width() - 2, desktop->height() / 2}, QPoint(120, 0),
                   [&] { check(desktop->width() > beforeResize.width(), "resize while editing"); });
        dialog->reject();
    });
    custom->click();
    check(desktop->geometry() == beforeResize, "cancel rolls resize back");

    if (qEnvironmentVariableIsSet("DESKTOOLS_BLUR_PROBE"))
    {
        // Test against a high-frequency pattern in our own window, on an interactive desktop.
        QWidget stripes(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        stripes.setGeometry(desktop->geometry());
        QPixmap pattern(8, 8);
        pattern.fill(Qt::black);
        QPainter p(&pattern);
        p.fillRect(0, 0, 4, 8, Qt::white);
        p.end();
        QPalette palette;
        palette.setBrush(QPalette::Window, pattern);
        stripes.setPalette(palette);
        stripes.setAutoFillBackground(true);
        stripes.show();
        desktop->raise();
        auto contrast = [&] {
            waitFor(280);
            auto *s = desktop->screen();
            auto pt = desktop->pos() - s->geometry().topLeft() + QPoint(38, 10);
            const auto scan = s->grabWindow(0, pt.x(), pt.y(), 172, 2).toImage();
            int low = 255, high = 0;
            for (int x = 0; x < scan.width(); ++x)
            {
                int value = qGray(scan.pixel(x, 0));
                low = qMin(low, value);
                high = qMax(high, value);
            }
            fprintf(stderr, "probe min %d max %d mask %d\n", low, high, !desktop->mask().isEmpty());
            return high - low;
        };
        QTimer::singleShot(100, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            dialog->findChild<QTabBar *>()->setCurrentIndex(Monitor::AppearancePage);
            for (auto *s : dialog->findChildren<QSlider *>())
                if (s->accessibleName() == "背景不透明度")
                    s->setValue(12);
            find(dialog, "背景模糊")->click();
            desktop->raise();
            const int clear = contrast();
            find(dialog, "背景模糊")->click();
            const int blurred = contrast();
            check(clear > 140 && blurred < clear / 3, "live desktop background blur");
            dialog->reject();
        });
        custom->click();
    }
    page->setSamplingEnabled(false);
    check(!desktop->isVisible(), "master switch hides desktop");
    expectSampler(page, false);
    const auto stoppedCount = deliveries.size();
    waitFor(1150);
    check(stoppedCount == deliveries.size(), "no deliveries while disabled");
    window.setCurrentWidget(home);
    window.setCurrentWidget(page);
    expectSampler(page, false);
    page->setSamplingEnabled(true);
    expectSampler(page, true);
    check(desktop->isVisible(), "master switch restores desktop");
    desktop->close();
    check(!toggle->isChecked() && !desktop->isVisible(), "desktop close sync");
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
