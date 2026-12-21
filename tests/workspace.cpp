#include "app/mainwindow.h"
#include "plugins/builtinplugins.h"
#include "ui/panelstyle.h"
#include "ui/actionscene.h"
#include <QtWidgets>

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

static void require(bool ok, const char *what)
{
    if (!ok)
        qFatal("FAIL: %s", what);
}

int main(int argc, char **argv)
{
    if (argc > 1 && QByteArray(argv[1]) == "plugins")
    {
        puts(
            R"({"ok":true,"plugins":[{"id":"batch-rename","name":"批量重命名","installed":"1.0.1","canOpen":true},{"id":"file-search","name":"文件快速搜索","available":"1.1.0"},{"id":"calendar","name":"日历","available":"1.0.0"}]})");
        return 0;
    }
    if (argc > 1 && QByteArray(argv[1]) == "plugin-open")
    {
        puts(R"({"ok":true,"version":"1.0.1"})");
        return 0;
    }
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
    qputenv("DESKTOOLS_RELEASE_HELPER", app.applicationFilePath().toUtf8());
    const auto args = app.arguments();
    const auto preview = qEnvironmentVariable("DESKTOOLS_WORKSPACE_PREVIEWS");
    if (args.value(1) == "--builtin-plugin")
    {
        QTimer::singleShot(320, [&] {
            for (auto *w : app.topLevelWidgets())
            {
                if (!w->isVisible() || w->objectName() != "panel")
                    continue;
                QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
                QApplication::sendEvent(w, &tab);
                require(w->focusWidget(), "plugin keyboard focus");
                if (!preview.isEmpty())
                    w->grab().save(QDir(preview).filePath("plugin-" + args.value(3) + ".png"));
                QFile marker(qEnvironmentVariable("DESKTOOLS_CHECK_ENTRY") + "-" + args.value(3));
                require(marker.open(QIODevice::WriteOnly), "plugin entry marker");
                w->close();
                app.exit();
                return;
            }
            qFatal("missing plugin window");
        });
        return runBuiltinPlugin(args.value(2), args.value(3) == "dark", storage.path(), args.value(7));
    }
    const auto marker = storage.filePath("entry");
    qputenv("DESKTOOLS_CHECK_ENTRY", marker.toUtf8());
    QSettings().setValue("keys/capture", "Ctrl+Shift+F8");
    QSettings().setValue("output", "C:/Users/Public/Videos/简助手");
    QTimer::singleShot(600, [&] {
        QWidget *panel = nullptr;
        for (auto *w : app.topLevelWidgets())
            if (w->objectName() == "panel")
                panel = w;
        require(panel && panel->isVisible(), "panel opens");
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
        require(!PanelStyle::landscape(false).isNull() && !PanelStyle::landscape(true).isNull(), "artwork embedded");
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
        auto plugin = [&](QString theme) {
            press("插件中心");
            settle(550);
            for (auto *b : panel->findChildren<QPushButton *>("pluginCardTarget"))
                if (b->isVisible() && b->accessibleName() == "打开 批量重命名")
                {
                    b->setFocus();
                    for (auto type : {QEvent::KeyPress, QEvent::KeyRelease})
                    {
                        QKeyEvent space(type, Qt::Key_Space, Qt::NoModifier);
                        QApplication::sendEvent(b, &space);
                    }
                    for (int i = 0; i < 60 && !QFileInfo::exists(marker + "-" + theme); ++i)
                        settle(100);
                    require(QFileInfo::exists(marker + "-" + theme), "plugin launched with requested theme via card");
                    settle(300);
                    return;
                }
            qFatal("missing installed plugin card");
        };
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
        plugin("light");
        press("设置");
        press("深色");
        save("dark-settings");
        plugin("dark");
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
    return runMainWindow(app, false);
}
