#include "app/mainwindow.h"
#include "ui/panelstyle.h"
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <functional>

unsigned int showPanelMessage() { return 0; }

static void check(bool ok, const char *message)
{
    if (!ok)
    {
        fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static QWidget *panel()
{
    for (auto *window : QApplication::topLevelWidgets())
        if (window->objectName() == "panel")
            return window;
    check(false, "main panel exists");
    return nullptr;
}

static void waitFor(const std::function<bool()> &condition, const char *message, int timeoutMs = 5000)
{
    QElapsedTimer timeout;
    timeout.start();
    while (!condition() && timeout.elapsed() < timeoutMs)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(10);
    }
    check(condition(), message);
}

static void confirmRestart()
{
    auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
    check(dialog, "restart confirmation is shown");
    for (auto *button : dialog->buttons())
        if (dialog->buttonRole(button) == QMessageBox::AcceptRole)
        {
            button->click();
            return;
        }
    check(false, "restart confirmation can be accepted");
}

static QSpinBox *screenshotDelay()
{
    for (auto *spin : panel()->findChildren<QSpinBox *>())
        if (spin->accessibleName() == "延时时间")
            return spin;
    check(false, "timed screenshot delay setting is available");
    return nullptr;
}

static void capture(const QString &name)
{
    const auto output = qEnvironmentVariable("DESKTOOLS_TEST_UPDATE_PREVIEWS");
    if (!output.isEmpty())
    {
        panel()->resize(panel()->minimumSize());
        QApplication::processEvents();
        check(panel()->grab(QRect(0, 0, panel()->width(), 75)).save(QDir(output).filePath(name + ".png")),
              "update toolbar screenshot is saved");
    }
}

int main(int argc, char **argv)
{
    const QByteArray command = argc > 1 ? argv[1] : "";
    const QDir fixture(qEnvironmentVariable("DESKTOOLS_TEST_UPDATE_DIR"));
    if (command == "plugins")
    {
        puts(R"({"ok":true,"plugins":[]})");
        return 0;
    }
    if (command == "check")
    {
        if (fixture.exists("downloaded"))
            puts(R"({"ok":true,"version":"1.1.0","ready":true})");
        else
            puts(R"({"ok":true,"version":"1.1.0","download":1024})");
        return 0;
    }
    if (command == "prepare")
    {
        puts(R"({"progress":0.5})");
        fflush(stdout);
        for (int attempt = 0; attempt < 500 && !fixture.exists("finish-download"); ++attempt)
            QThread::msleep(10);
        if (!fixture.exists("finish-download"))
            return 1;
        QFile marker(fixture.filePath("downloaded"));
        if (!marker.open(QIODevice::WriteOnly))
            return 1;
        puts(R"({"ok":true,"version":"1.1.0","ready":true})");
        return 0;
    }
    if (command == "apply")
    {
        QSettings saved(fixture.filePath("DeskToolsTests/UpdateFlowTests.ini"), QSettings::IniFormat);
        if (saved.value("ui/theme").toInt() != 1)
            return 1;
        QFile handoff(fixture.filePath("update-handoff"));
        return handoff.open(QIODevice::WriteOnly) ? 0 : 1;
    }

    QApplication app(argc, argv);
    app.setOrganizationName("DeskToolsTests");
    app.setApplicationName("UpdateFlowTests");
    app.setApplicationVersion("1.0.0");
    app.setStyle("Fusion");
    app.setFont(PanelStyle::interfaceFont());
    app.setWindowIcon(app.style()->standardIcon(QStyle::SP_ComputerIcon));
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir storage;
    check(storage.isValid(), "isolated settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, storage.path());
    const auto handoffPath = storage.filePath("update-handoff");
    qputenv("DESKTOOLS_TEST_UPDATE_DIR", storage.path().toLocal8Bit());
    qputenv("DESKTOOLS_INSTALLED", "1");
    qputenv("DESKTOOLS_RELEASE_HELPER", app.applicationFilePath().toLocal8Bit());
    {
        QSettings settings;
        settings.setValue("updates/automatic", command == "--startup-checks");
        settings.setValue("updates/lastCheck", QDate::currentDate());
        settings.setValue("monitor/enabled", false);
        settings.sync();
    }
    if (command == "--startup-checks")
    {
        for (const bool trayStartup : {false, true})
        {
            QTimer::singleShot(0, &app, [&] {
                auto *status = panel()->findChild<QLabel *>("updateStatus");
                check(status->text().startsWith("上次检查"), "startup has a check recorded for today");
                waitFor([&] { return status->text().startsWith("发现可用版本"); },
                        "startup checks again even after a successful check today", 9000);
                app.exit(0);
            });
            runMainWindow(app, trayStartup);
        }
        puts("PASS: normal and tray startup both check for updates on the same day");
        return 0;
    }

    bool stayedOpen = false;
    QTimer::singleShot(0, &app, [&] {
        auto *top = panel()->findChild<QToolButton *>("updateShortcut");
        check(top && !top->isVisible(), "toolbar hides the update action before a version is found");
        auto *checkButton = panel()->findChild<QPushButton *>("updateCheck");
        check(checkButton, "manual update check is available");
        checkButton->click();
        waitFor([&] { return top->isVisible() && top->isEnabled(); }, "new version appears in the toolbar");
        check(top->accessibleName() == "下载更新" && !top->icon().isNull(), "update icon names the download action");
        QApplication::processEvents();
        check(top->y() >= 0 && top->y() <= 10, "title actions stay near the top of the panel");
        for (const auto *name : {"folderShortcut", "lockWindow", "windowControl", "closeWindow"})
        {
            auto *control = top->parentWidget()->findChild<QToolButton *>(name);
            check(control && control->y() == top->y(), "all title actions align with the update button");
        }
        capture("update-available-light");
        top->click();
        waitFor([&] { return top->text() == "50%"; }, "toolbar click starts the download and shows progress");
        check(!top->isEnabled(), "a second click cannot start another download");
        capture("update-downloading-light");
        QFile finish(storage.filePath("finish-download"));
        check(finish.open(QIODevice::WriteOnly), "release the rest of the fake download");
        finish.close();
        waitFor([&] { return top->text() == "重启安装" && top->isEnabled(); }, "verified download offers restart");
        capture("update-ready-light");
        QSettings settings;
        settings.sync();
        const auto settingsPath = settings.fileName();
        check(QFile::rename(settingsPath, settingsPath + ".backup") && QDir().mkdir(settingsPath),
              "temporarily prevent writing the settings file");
        screenshotDelay()->setValue(17);
        QTimer::singleShot(0, &app, confirmRestart);
        top->click();
        QTimer::singleShot(150, &app, [&, settingsPath] {
            const auto status = panel()->findChild<QLabel *>("updateStatus")->text();
            if (!status.contains("无法保存当前配置"))
                fprintf(stderr, "Update status: %s\n", qPrintable(status));
            check(status.contains("无法保存当前配置"), "the user sees why restart is blocked");
            check(QDir().rmdir(settingsPath) && QFile::rename(settingsPath + ".backup", settingsPath),
                  "restore the settings fixture");
            stayedOpen = true;
            // End the test loop even when the visible panel handles Close by hiding to the tray.
            app.exit(0);
        });
    });
    runMainWindow(app, false);
    check(stayedOpen && !QFileInfo::exists(handoffPath), "restart waits until preferences can be saved");
    puts("PASS: settings write failure keeps the current version open");
    fflush(stdout);

    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, [] { check(false, "confirmed restart exits the old version"); });
    QTimer::singleShot(0, &app, [&] {
        auto *top = panel()->findChild<QToolButton *>("updateShortcut");
        check(top->isVisible() && top->text() == "重启安装", "ready update is restored after reopening");
        screenshotDelay()->setValue(23);
        for (auto *button : panel()->findChildren<QAbstractButton *>())
            if (button->accessibleName() == "深色")
                button->click();
        check(PanelStyle::darkTheme(), "the selected dark theme is applied");
        capture("update-ready-dark");
        auto *dialogWatch = new QTimer(panel());
        QObject::connect(dialogWatch, &QTimer::timeout, dialogWatch, [dialogWatch] {
            if (QApplication::activeModalWidget())
            {
                dialogWatch->stop();
                confirmRestart();
            }
        });
        dialogWatch->start(10);
        deadline.start(7000);
        top->click();
    });
    runMainWindow(app, false);
    deadline.stop();
    waitFor([&] { return QFileInfo::exists(handoffPath); }, "the update helper sees the saved preferences at handoff");

    app.setApplicationVersion("1.1.0");
    QTimer::singleShot(0, &app, [&] {
        check(screenshotDelay()->value() == 23 && PanelStyle::darkTheme(), "the new version restores screenshot and appearance settings");
        check(panel()->findChild<QToolButton *>("updateShortcut")->isHidden(), "the installed update is removed from the toolbar");
        app.exit(0);
    });
    runMainWindow(app, false);
    puts("PASS: toolbar update, download progress, restart, and saved preferences");
}
