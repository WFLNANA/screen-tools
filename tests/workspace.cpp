#include "app/mainwindow.h"
#include "app/skyline.h"
#include "ui/panelstyle.h"
#include "ui/actionscene.h"
#include <QtWidgets>
#include <windows.h>
#include <psapi.h>

static void reportMemory(const char *phase)
{
    PROCESS_MEMORY_COUNTERS_EX usage{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&usage), sizeof usage))
        qFatal("Cannot read process memory");
    printf("%-16s private %6.1f MiB   working set %6.1f MiB   widgets %lld\n", phase,
           usage.PrivateUsage / 1048576., usage.WorkingSetSize / 1048576., QApplication::allWidgets().size());
    fflush(stdout);
}

unsigned int showPanelMessage()
{
    return 0;
}

static void settle(int ms = 140)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

template <typename Predicate> static void waitFor(Predicate ready, int timeout = 2000)
{
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < timeout)
        settle(30);
}

static void require(bool ok, const char *what)
{
    if (!ok)
        qFatal("FAIL: %s", what);
}

static void checkSkyline(QWidget *panel)
{
    Skyline *bar = nullptr;
    for (auto *w : QApplication::topLevelWidgets())
        if (w->objectName() == "skyline")
            bar = dynamic_cast<Skyline *>(w);
    require(bar, "live skyline in main panel");
    const auto geometry = QApplication::primaryScreen()->geometry();
    QPoint pointer = geometry.center();
    const auto edge = QPoint(geometry.center().x(), geometry.top() + 1);
    bar->pointerPosition = [&] { return pointer; };
    bar->dismiss();
    settle();
    auto enter = [&] {
        pointer = edge;
        settle(500);
        waitFor([&] { return bar->isVisible() && bar->geometry().topLeft() == geometry.topLeft(); });
        if (!bar->isVisible() || bar->geometry().topLeft() != geometry.topLeft())
            qWarning() << "top geometry:" << "visible" << bar->isVisible() << "bar" << bar->geometry()
                       << "screen" << geometry << "enabled" << bar->options().enabled << "wait" << bar->options().wait
                       << "fullscreen" << Skyline::fullscreenOn(*QApplication::primaryScreen());
        require(bar->isVisible() && bar->geometry().topLeft() == geometry.topLeft(), "skyline on active desktop");
    };
    auto away = [&] {
        pointer = geometry.center();
        settle(740);
        require(!bar->isVisible(), "leaving retracts skyline");
    };
    auto center = [&](int index) {
        const qreal step = qMin(131., geometry.width() / 10.5);
        const qreal span = qMin(geometry.width() * .99, step * 10.05);
        const qreal sag = qBound(37., geometry.width() * .042, 68.);
        const qreal x = step * (index - 4);
        return QPoint(qRound(geometry.width() * .5 + x),
                      qRound(sag - (sag + 3) * 4 * x * x / (span * span) + 10 + qMin(87., step * .756) * .52));
    };
    auto mouse = [&](QEvent::Type type, QPoint p) {
        const auto g = bar->mapToGlobal(p);
        QMouseEvent event(type, p, g, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar, &event);
    };
    auto click = [&](int i) {
        mouse(QEvent::MouseButtonPress, center(i));
        mouse(QEvent::MouseButtonRelease, center(i));
        settle(270);
    };
    enter();
    require(QApplication::activeWindow() != bar, "passive toolbar does not activate");
    const auto preview = qEnvironmentVariable("DESKTOOLS_SKYLINE_PREVIEW");
    if (!preview.isEmpty())
        require(bar->grab().save(preview), "native toolbar preview");
    require(bar->grab().toImage().pixelColor(2, 2).alpha() == 0, "corners remain transparent");
    auto hit = [&](QPoint point) {
        const auto hwnd = reinterpret_cast<HWND>(bar->winId());
        const auto native = point * bar->devicePixelRatioF();
        POINT pt{native.x(), native.y()};
        require(ClientToScreen(hwnd, &pt), "map native hit position");
        return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y));
    };
    for (int i = 0; i < 9; ++i)
        require(hit(center(i)) == HTCLIENT, "Windows directs clicks to each hanging tool");
    require(hit((center(3) + center(4)) / 2) == HTTRANSPARENT && hit({5, 5}) == HTTRANSPARENT,
            "Windows passes clicks through the gaps and margins");
    pointer = geometry.center();
    settle(125);
    require(bar->isVisible(), "delay allows reaching adjacent hangers");
    enter();
    away();
    for (auto *s : QApplication::screens())
    {
        pointer = s->geometry().topLeft() + QPoint(s->geometry().width() / 2, 1);
        settle(460);
        require(bar->isVisible() && bar->screen() == s && bar->geometry().topLeft() == s->geometry().topLeft(),
                "pointer selects correct monitor");
        away();
    }
    panel->hide();
    settle();
    enter();
    click(4);
    require(!bar->isVisible() && panel->isVisible() && panel->findChild<QLabel *>("pageTitle")->isVisible(),
            "center pendant opens expanded panel from tray");
    pointer = geometry.center();
    settle();
    enter();
    mouse(QEvent::MouseButtonPress, center(0));
    mouse(QEvent::MouseMove, center(2));
    mouse(QEvent::MouseButtonRelease, center(2));
    settle(350);
    require(QSettings().value("skyline/order").toStringList().value(2) == "area", "drag saves new order");
    auto chooseMenu = [&](int i, QString option) {
        QTimer::singleShot(130, bar, [&] {
            auto *m = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            require(m, "hanger context menu");
            auto *sub = m->actions().first()->menu();
            require(sub, "replacement submenu");
            QTimer::singleShot(1400, m, &QMenu::close);
            m->setActiveAction(m->actions().first());
            QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
            QApplication::sendEvent(m, &right);
            for (auto *a : sub->actions())
                if (a->text() == option)
                {
                    sub->setActiveAction(a);
                    QKeyEvent enterKey(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                    QApplication::sendEvent(sub, &enterKey);
                    return;
                }
            qFatal("missing replacement option");
        });
        QContextMenuEvent context(QContextMenuEvent::Mouse, center(i), bar->mapToGlobal(center(i)));
        QApplication::sendEvent(bar, &context);
        settle(200);
    };
    chooseMenu(0, "健康助手");
    require(QSettings().value("skyline/order").toStringList().first() == "health", "menu persists replacement");
    click(0);
    require(panel->findChild<QLabel *>("pageTitle")->text() == "健康助手", "replacement opens the correct tool");
    pointer = geometry.center();
    settle();
    for (auto *b : panel->findChildren<QAbstractButton *>())
        if (b->isVisible() && b->text() == "晾衣绳")
        {
            b->click();
            break;
        }
    settle(240);
    QCheckBox *enabled = nullptr;
    for (auto *b : panel->findChildren<QCheckBox *>())
        if (b->accessibleName() == "启用晾衣绳")
            enabled = b;
    require(enabled && enabled->isVisible() && enabled->isChecked(), "settings switch is present");
    enabled->click();
    pointer = edge;
    settle(400);
    require(!bar->isVisible() && !QSettings().value("skyline/enabled", true).toBool(), "disabled survives edge hover");
    enabled->click();
    enter();
    away();
    const auto dir = qEnvironmentVariable("DESKTOOLS_WORKSPACE_PREVIEWS");
    auto save = [&](QString name) {
        settle(680);
        if (!dir.isEmpty())
            require(panel->grab().save(QDir(dir).filePath("rope-" + name + ".png")), "save rope preview");
    };
    const auto tabs = [&](QString name) -> QTabBar * {
        for (auto *t : panel->findChildren<QTabBar *>())
            if (t->isVisible() && t->accessibleName() == name)
                return t;
        qFatal("missing skyline tabs %s", qPrintable(name));
        return nullptr;
    };
    auto *edges = tabs("显示位置");
    auto *sections = tabs("晾衣绳设置分区");
    auto button = [&](QString text) -> QAbstractButton * {
        for (auto *b : panel->findChildren<QAbstractButton *>())
            if (b->isVisible() && b->objectName() != "navItem" && (b->text() == text || b->accessibleName() == text))
                return b;
        qFatal("missing skyline button %s", qPrintable(text));
        return nullptr;
    };
    auto field = [&](QString name) -> QSpinBox * {
        for (auto *f : panel->findChildren<QSpinBox *>())
            if (f->isVisible() && f->accessibleName() == name)
                return f;
        qFatal("missing skyline field %s", qPrintable(name));
        return nullptr;
    };
    button("恢复默认排列")->click();
    save("top");
    button("工具面板")->click();
    button("系统信息")->click();
    require(!bar->options().order.contains(Skyline::Action::Panel) &&
            bar->options().order.last() == Skyline::Action::System, "custom order without panel");
    edges->setCurrentIndex(1);
    save("left");
    sections->setCurrentIndex(1);
    field("触发延迟")->setValue(240);
    field("隐藏延迟")->setValue(200);
    save("trigger");
    sections->setCurrentIndex(2);
    field("图标大小")->setValue(36);
    field("挂件圆角")->setValue(10);
    field("图标间距")->setValue(28);
    field("展开时长")->setValue(260);
    field("收起时长")->setValue(170);
    button("显示名称")->click();
    button("悬停放大")->click();
    for (auto *box : panel->findChildren<QComboBox *>())
        if (box->accessibleName() == "动画效果")
            box->setCurrentIndex(3);
    require(!field("展开时长")->isEnabled(), "disabled animation duration");
    require(!field("距顶部最大距离")->isEnabled(), "top distance disabled on the side");
    require(!field("文字大小")->isEnabled(), "font size disabled when labels hidden");
    {
        QSettings settings;
        Skyline loaded(settings);
        const auto &o = loaded.options();
        require(o.edge == Skyline::Edge::Left && o.order == bar->options().order && o.wait == 240 && o.hideDelay == 200 &&
                    !o.labels && !o.zoom && o.effect == Skyline::Effect::None && o.size == 36 && o.radius == 10 &&
                    o.gap == 28 && o.enter == 260 && o.exit == 170, "reload skyline options");
    }
    for (int i : {1, 2})
    {
        edges->setCurrentIndex(i);
        const auto side = QPoint(i == 1 ? geometry.left() : geometry.right(), geometry.center().y());
        pointer = edge;
        settle(360);
        require(!bar->isVisible(), "inactive edge ignored");
        pointer = side;
        settle(130);
        require(!bar->isVisible(), "wait before trigger");
        pointer = geometry.center();
        settle(220);
        require(!bar->isVisible(), "short dwell cancelled");
        pointer = side;
        settle(420);
        waitFor([&] {
            return bar->isVisible() && bar->height() == geometry.height() &&
                   (i == 1 ? bar->geometry().left() == geometry.left() : bar->geometry().right() == geometry.right());
        });
        if (!bar->isVisible() || bar->height() != geometry.height() ||
            (i == 1 ? bar->geometry().left() != geometry.left() : bar->geometry().right() != geometry.right()))
            qWarning() << "side geometry:" << i << "visible" << bar->isVisible() << "bar" << bar->geometry()
                       << "screen" << geometry;
        require(bar->isVisible() && bar->height() == geometry.height() &&
                    (i == 1 ? bar->geometry().left() == geometry.left() : bar->geometry().right() == geometry.right()),
                "side geometry");
        if (!dir.isEmpty())
            bar->grab().save(QDir(dir).filePath(QString("side-%1.png").arg(i)));
        pointer = geometry.center();
        settle(100);
        pointer = side;
        settle(250);
        require(bar->isVisible(), "return cancels hide");
        away();
    }
    button("显示名称")->click();
    for (auto *box : panel->findChildren<QComboBox *>())
        if (box->accessibleName() == "动画效果")
            box->setCurrentIndex(2);
    save("right");
    sections->setCurrentIndex(1);
    edges->setCurrentIndex(0);
    field("触发延迟")->setValue(0);
    save("top-trigger");
    sections->setCurrentIndex(2);
    require(field("距顶部最大距离")->isEnabled() && field("文字大小")->isEnabled(), "top appearance controls");
    field("卡片整体大小")->setValue(150);
    field("图标大小")->setValue(144);
    field("图标间距")->setValue(240);
    field("文字大小")->setValue(48);
    field("距顶部最大距离")->setValue(240);
    {
        QSettings settings;
        Skyline loaded(settings);
        const auto &o = loaded.options();
        require(o.size == 144 && o.gap == 240 && o.textSize == 48 && o.topDistance == 240 && o.cardScale == 150,
                "expanded appearance settings persist");
    }
    enter();
    const auto deepImage = bar->grab().toImage();
    const auto dpr = deepImage.devicePixelRatio();
    require(deepImage.pixelColor(deepImage.width() / 2, qRound(240 * dpr)).alpha() > 0,
            "cord reaches maximum configured top distance");
    const auto deepHeight = bar->height();
    away();
    save("expanded-range");
    field("距顶部最大距离")->setValue(0);
    enter();
    require(bar->height() <= deepHeight - 230, "flat cord removes the configured depth");
    away();
    field("卡片整体大小")->setValue(100);
    field("距顶部最大距离")->setValue(70);
    field("图标大小")->setValue(36);
    field("图标间距")->setValue(28);
    field("文字大小")->setValue(14);
    sections->setCurrentIndex(1);
    QWidget fullscreen;
    fullscreen.setScreen(QApplication::primaryScreen());
    fullscreen.showMaximized();
    settle(320);
    require(!Skyline::fullscreenOn(*fullscreen.screen()), "maximized app allowed");
    fullscreen.showFullScreen();
    settle(350);
    require(Skyline::fullscreenOn(*fullscreen.screen()), "fullscreen app detected");
    pointer = edge;
    settle(440);
    require(!bar->isVisible(), "fullscreen suppresses trigger");
    pointer = geometry.center();
    button("全屏时暂停边缘触发")->click();
    enter();
    button("全屏时暂停边缘触发")->click();
    require(!bar->isVisible(), "changing full screen rule closes existing bar");
    fullscreen.hide();
    pointer = geometry.center();
    settle(300);
    enter();
    away();
    QTimer::singleShot(450, panel, [&] {
        auto *trial = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        require(trial && trial->isFullScreen(), "open interactive trial");
        auto *demo = dynamic_cast<Skyline *>(trial->findChild<QWidget *>("skylineTrial"));
        require(demo, "trial bar");
        demo->pointerPosition = [&] { return pointer; };
        pointer = geometry.center();
        settle(150);
        pointer = edge;
        settle(400);
        require(demo->isVisible() && !bar->isVisible(), "trial isolated from desktop");
        if (!dir.isEmpty())
            trial->grab().save(QDir(dir).filePath("rope-trial.png"));
        trial->findChild<QCheckBox *>()->click();
        settle(130);
        require(!demo->isVisible(), "simulated fullscreen closes trial");
        pointer = geometry.center();
        trial->reject();
    });
    button("试用触发")->click();
    sections->setCurrentIndex(2);
    save("style");
    auto nav = [&](QString text) {
        for (auto *b : panel->findChildren<QPushButton *>("navItem"))
            if (b->text() == text)
                b->click();
        settle(220);
    };
    nav("设置");
    require(!enabled->isVisible(), "toggle hidden on other pages");
    button("深色")->click();
    settle(300);
    nav("晾衣绳");
    edges->setCurrentIndex(2);
    save("dark");
    require(PanelStyle::darkTheme(), "dark theme active");
    for (auto *box : panel->findChildren<QComboBox *>())
        if (box->accessibleName() == "动画效果")
            require(box->width() >= 130 && box->currentText() == "淡入淡出", "animation name visible");
    edges->setCurrentIndex(0);
    sections->setCurrentIndex(0);
    panel->resize(panel->minimumSize());
    save("small");
    require(panel->findChild<QWidget *>("skylinePreview")->width() <= panel->width() - 170,
            "small panel has no horizontal clipping");
    QTemporaryDir isolated;
    QSettings custom(isolated.filePath("custom.ini"), QSettings::IniFormat);
    custom.setValue("skyline/enabled", false);
    custom.setValue("skyline/order", QStringList{"color", "missing", "color", "long"});
    Skyline filtered(custom);
    require(!filtered.options().enabled && filtered.options().wait == Skyline::Options{}.wait &&
                filtered.options().order == Skyline::Order{Skyline::Action::Color, Skyline::Action::Long},
            "ignore invalid and duplicate tools while preserving defaults");
    printf("PASS: skyline on %lld screen(s), drag, settings, edges, delays, fullscreen, trial, themes, defaults\n",
           static_cast<long long>(QApplication::screens().size()));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon("package/app.ico"));
    app.setOrganizationName("DeskToolsTests");
    app.setApplicationName("WorkspaceTests");
    app.setApplicationVersion("1.0.0");
    app.setQuitOnLastWindowClosed(false);
    app.setFont(PanelStyle::interfaceFont());
    QTemporaryDir storage;
    require(storage.isValid(), "isolated settings");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, storage.path());
    const auto args = app.arguments();
    const bool measure = args.contains("--memory");
    if (measure)
    {
        reportMemory("application");
        QSettings().setValue("monitor/enabled", !args.contains("--no-monitor"));
    }
    const auto preview = qEnvironmentVariable("DESKTOOLS_WORKSPACE_PREVIEWS");
    QSettings().setValue("ui/page", 999);
    QSettings().setValue("keys/capture", "Ctrl+Shift+F8");
    if (!preview.isEmpty())
        QSettings().setValue("keys/record", "Ctrl+Shift+F9");
    QSettings().setValue("output", "C:/Users/Public/Videos/简助手");
    QTimer::singleShot(600, [&] {
        QWidget *panel = nullptr;
        for (auto *w : app.topLevelWidgets())
            if (w->objectName() == "panel")
                panel = w;
        if (measure)
        {
            require(panel, "panel constructed");
            settle(2300);
            reportMemory(panel->isVisible() ? "startup-visible" : "startup-tray");
            panel->setAttribute(Qt::WA_ShowWithoutActivating);
            panel->show();
            settle(1000);
            reportMemory("quick");
            panel->hide();
            settle(1600);
            reportMemory("hidden");
            panel->show();
            settle();
        }
        require(panel && panel->isVisible(), "panel opens");
        require(!panel->findChild<QWidget *>("skylinePreview"), "quick mode defers the skyline settings editor");
        require(QSettings().value("ui/page").toInt() == 0, "unknown saved page falls back to screenshots");
        if (args.contains("--skyline"))
        {
            checkSkyline(panel);
            app.exit();
            return;
        }
        auto save = [&](QString name) {
            const auto dir = qEnvironmentVariable("DESKTOOLS_WORKSPACE_PREVIEWS");
            if (!dir.isEmpty())
                require(panel->grab().save(QDir(dir).filePath(name + ".png")), "save preview");
        };
        auto press = [&](const QString &name) {
            for (auto *b : panel->findChildren<QAbstractButton *>())
                if (b->isVisible() && (b->accessibleName() == name || b->text() == name))
                {
                    b->click();
                    settle(220);
                    return;
                }
            qFatal("missing visible action: %s", qPrintable(name));
        };
        if (measure)
        {
            press("展开面板");
            reportMemory("screenshot");
            press("录屏");
            reportMemory("recording");
            press("设置");
            reportMemory("settings");
            panel->hide();
            settle(2500);
            reportMemory("tray");
            app.exit();
            return;
        }
        require(PanelStyle::landscape(false).size() == PanelStyle::landscapeSize &&
                    PanelStyle::landscape(true).size() == PanelStyle::landscapeSize, "artwork embedded");
        const auto key = PanelStyle::landscape(false).cacheKey();
        panel->hide();
        const auto small = PanelStyle::landscape(false, {160, 90});
        require(small.cacheKey() != key && small.size() == QSize(842, 222), "hiding releases full-size panoramas");
        require(PanelStyle::landscape(false, {160, 90}).cacheKey() == small.cacheKey(), "reuse the preview image");
        panel->show();
        settle();
        auto checkQuickTools = [&](int expected) {
            int visible = 0;
            QRect previous;
            for (auto *tool : panel->findChildren<QToolButton *>("quickTool"))
            {
                if (!tool->isVisible())
                    continue;
                ++visible;
                const QRect bounds = tool->geometry();
                require(tool->parentWidget()->rect().contains(bounds) && !previous.intersects(bounds),
                        "quick tools fit inside the toolbar without overlap");
                require(tool->fontMetrics().horizontalAdvance(tool->text()) <= tool->width() &&
                            !tool->icon().isNull() && tool->focusPolicy() == Qt::StrongFocus,
                        "quick tools have room for labels, artwork and keyboard focus");
                previous = bounds;
            }
            require(visible == expected, "visible quick tool count");
        };
        checkQuickTools(7);
        require(PanelStyle::theme() == PanelStyle::Theme::Frost, "fresh profile starts with frost");
        auto checkOptions = [&] {
            QList<QRect> targets;
            for (auto *option : panel->findChildren<QPushButton *>("quickOption"))
            {
                const QRect box(option->mapTo(panel, QPoint()), option->size());
                require(option->isVisible() && panel->childAt(box.center()) == option,
                        "secondary quick actions receive the click");
                for (auto previous : targets)
                    require(!box.intersects(previous), "quick action bounds do not overlap");
                targets.append(box);
            }
            require(targets.size() == 5, "all secondary actions are present");
        };
        checkOptions();
        if (args.contains("--settings"))
        {
            press("设置");
            auto *tabs = panel->findChild<QTabBar *>("settingsTabs");
            require(tabs && tabs->count() == 5, "settings sections");
            panel->resize(1088, 712);
            settle();
            save("settings-light");
            tabs->setFocus();
            QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
            QApplication::sendEvent(tabs, &right);
            require(tabs->currentIndex() == 1 && panel->findChild<QPushButton *>("shortcutEditor")->isVisible(),
                    "keyboard opens shortcuts");
            for (int i = 1; i < tabs->count(); ++i)
            {
                tabs->setCurrentIndex(i);
                settle();
                save(QString("section-%1").arg(i));
            }
            tabs->setCurrentIndex(0);
            press("深色");
            save("settings-dark");
            press("极轨");
            press("柔和辉光");
            save("settings-glow");
            auto *area = panel->findChild<QScrollArea *>("settingsScroll");
            require(area && !area->verticalScrollBar()->isVisible(), "all glow controls fit the default window");
            panel->resize(panel->minimumSize());
            settle();
            save("settings-small");
            press("经典");
            press("浅色");
            save("settings-small-light");
            for (auto *option : panel->findChildren<QRadioButton *>())
                if (option->isVisible())
                    require(option->mapTo(panel, option->rect().topRight()).x() < panel->width(),
                            "theme and color options fit the minimum window");
            for (int i = 0; i < tabs->count(); ++i)
            {
                tabs->setCurrentIndex(i);
                settle();
                save(QString("small-section-%1").arg(i));
                require(area->widget()->width() <= area->viewport()->width(), "settings have no horizontal overflow");
            }
            puts("PASS: settings layout, tabs and appearance");
            app.exit();
            return;
        }
        // Allow live CPU and memory samples to populate documentation previews.
        if (!preview.isEmpty())
            settle(5500);
        save("quick");
        auto *tray = panel->findChild<QMenu *>("quickTray");
        require(tray, "tray launcher");
        tray->popup(panel->geometry().topLeft() + QPoint(45, 45));
        settle();
        require(tray->isVisible(), "tray shows");
        if (!preview.isEmpty())
            tray->grab().save(QDir(preview).filePath("tray.png"));
        tray->hide();
        QStringList pages;
        for (auto *button : panel->findChildren<QPushButton *>("navItem"))
            pages.append(button->text());
        require(pages == QStringList{"截图", "录屏", "晾衣绳", "工具箱", "备忘录", "健康助手", "系统信息", "设置"},
                "navigation contains the eight supported pages");
        press("展开面板");
        save("capture");
        auto findTabs = [&](const QString &name) {
            for (auto *bar : panel->findChildren<QTabBar *>())
                if (bar->accessibleName() == name)
                    return bar;
            qFatal("missing tab group %s", qPrintable(name));
            return static_cast<QTabBar *>(nullptr);
        };
        auto *scope = findTabs("全屏截图范围");
        auto *timing = findTabs("定时截图默认方式");
        scope->setCurrentIndex(1);
        settle();
        save("multi");
        timing->setCurrentIndex(0);
        settle();
        for (auto *field : panel->findChildren<QSpinBox *>())
        {
            if (field->accessibleName() == "延时时间")
                require(field->isVisible(), "delay input shown");
            if (field->accessibleName() == "截图次数")
                require(!field->isVisible(), "burst input hidden");
        }
        save("delay");
        timing->setCurrentIndex(1);
        for (auto *b : panel->findChildren<QPushButton *>("navItem"))
        {
            b->click();
            settle(340);
            require(panel->findChild<QLabel *>("pageTitle")->text() == b->text(), "page selected");
            if (!preview.isEmpty() && b->text() == "系统信息")
                settle(22000);
            if (b->text() == "工具箱")
            {
                int tools = 0;
                for (auto *action : panel->findChildren<QPushButton *>("workspaceAction"))
                    if (action->isVisible())
                    {
                        require(action->height() == 108, "tool action keeps its icon and caption visible");
                        ++tools;
                    }
                require(tools == 2, "both toolbox actions shown");
            }
            save(b->text());
        }
        auto *settings = findTabs("设置分区");
        for (int i = 1; i < 5; ++i)
        {
            settings->setCurrentIndex(i);
            settle();
            save(QString("settings-%1").arg(i));
        }
        settings->setCurrentIndex(0);
        press("设置");
        press("深色");
        save("dark-settings");
        press("快拍模式");
        save("dark");
        press("录制设置");
        save("dark-record");
        press("快拍模式");
        press("展开面板");
        require(panel->findChild<QLabel *>("pageTitle")->text() == "录屏", "mode remembers page");
        panel->resize(panel->minimumSize());
        settle();
        save("small");
        press("截图");
        save("small-capture");
        press("快拍模式");
        panel->resize(panel->minimumSize());
        settle();
        save("small-quick");
        checkQuickTools(7);
        checkOptions();
        QCheckBox *monitor = nullptr;
        for (auto *box : panel->findChildren<QCheckBox *>())
            if (box->accessibleName() == "启用系统信息")
                monitor = box;
        require(monitor && monitor->isChecked(), "system monitoring toggle");
        monitor->setChecked(false);
        settle();
        checkQuickTools(6);
        save("small-quick-no-monitor");
        monitor->setChecked(true);
        settle();
        checkQuickTools(7);
        // A tray shortcut must reopen the requested page even after the main window was closed to the tray.
        for (const auto &page : {QStringLiteral("设置"), QStringLiteral("工具箱"), QStringLiteral("健康助手")})
        {
            panel->hide();
            // Finish the Windows focus change before simulating a separate tray invocation.
            settle(260);
            tray->popup(panel->geometry().topLeft() + QPoint(45, 45));
            require(tray->isVisible(), "tray popup opens with the panel hidden");
            bool clicked = false;
            for (auto *button : tray->findChildren<QPushButton *>())
                if (button->text() == page && button->isVisible())
                {
                    clicked = true;
                    button->click();
                    break;
                }
            settle(240);
            const auto selected = panel->findChild<QLabel *>("pageTitle")->text();
            fprintf(stderr, "Tray: %s, clicked=%d menu=%d visible=%d page=%s\n", qPrintable(page), clicked,
                    tray->isVisible(), panel->isVisible(), qPrintable(selected));
            fflush(stderr);
            require(clicked && !tray->isVisible() && panel->isVisible() && selected == page,
                    "tray shortcut restores the requested page");
        }
        puts("PASS: quick panel, navigation, themes and restored recording workspace");
        app.exit();
    });
    return runMainWindow(app, measure);
}
