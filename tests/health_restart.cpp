#include "app/mainwindow.h"
#include "capture/timedscreenshot.h"
#include "display/eyes.h"
#include "recording/recordhud.h"
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>

// Simulate display effects while running the real panel and settings code.
static int activeStrength = 0;
static bool greenActive = false;
static bool rejectNextGamma = false;

Eyes::Eyes() = default;

QString Eyes::restore(bool gamma, bool color)
{
    if (gamma)
        activeStrength = 0;
    if (color)
        green(false);
    return {};
}

QString Eyes::gamma(int strength)
{
    if (strength && rejectNextGamma)
    {
        rejectNextGamma = false;
        return "Test display is still starting";
    }
    activeStrength = strength;
    return {};
}

bool Eyes::hasGamma() const
{
    return activeStrength != 0;
}

QString Eyes::green(bool enabled)
{
    greenActive = enabled;
    if (enabled)
        records.insert("window", true);
    else
        records.remove("window");
    return {};
}

unsigned int showPanelMessage()
{
    return 0;
}

static void check(bool ok, const char *message)
{
    if (!ok)
    {
        fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static QAbstractButton *buttonNamed(const QString &name)
{
    for (auto *window : QApplication::topLevelWidgets())
        for (auto *control : window->findChildren<QAbstractButton *>())
            if (control->accessibleName() == name || control->text() == name)
                return control;
    check(false, "named button exists");
    return nullptr;
}

template <class T> static T *panelControl(const QString &name)
{
    for (auto *window : QApplication::topLevelWidgets())
        if (window->objectName() == "panel")
            for (auto *control : window->findChildren<T *>())
                if (control->accessibleName() == name)
                    return control;
    check(false, "main panel control exists");
    return nullptr;
}

static void confirmRecordingAudio()
{
    panelControl<QAbstractButton>("录屏")->click();
    panelControl<QAbstractButton>("全屏录制")->click();
    RecordHud *hud = nullptr;
    for (auto *widget : QApplication::topLevelWidgets())
        if (auto *candidate = dynamic_cast<RecordHud *>(widget); candidate && candidate->isVisible())
            hud = candidate;
    check(hud, "full-screen recording preparation is open");
    auto *start = hud->findChild<QPushButton *>("startRecording");
    auto *startMode = hud->findChild<QFrame *>("recordingStartMode");
    check(start && startMode, "recording timing controls are available");
    for (auto *source : hud->findChildren<QPushButton *>("recordingAudioSource"))
        source->click();
    for (auto *mode : startMode->findChildren<QRadioButton *>())
        if (mode->text() == "指定时间")
            mode->click();
    start->click();
    check(!hud->preparing(), "confirmed recording preparation");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName("DeskToolsTests");
    app.setApplicationName("HealthRestartTests");
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir storage;
    check(storage.isValid(), "temporary settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, storage.path());
    {
        QSettings settings;
        settings.setValue("output", storage.path());
        settings.setValue("monitor/enabled", false);
    }

    QTimer::singleShot(0, &app, [&] {
        panelControl<QComboBox>("定时截图默认方式")->setCurrentIndex(1);
        panelControl<QSpinBox>("延时时间")->setValue(17);
        panelControl<QSpinBox>("截图间隔")->setValue(3);
        panelControl<QSpinBox>("截图次数")->setValue(8);
        panelControl<QComboBox>("全屏截图范围")->setCurrentIndex(1);
        panelControl<QComboBox>("录制分辨率")->setCurrentIndex(0);
        confirmRecordingAudio();
        panelControl<QComboBox>("全屏录制范围")->setCurrentIndex(1);
        panelControl<QSpinBox>("分钟")->setValue(45);
        panelControl<QLineEdit>("提醒名称，可选")->setText("重启测试提醒");
        buttonNamed("添加提醒")->click();
        auto *blue = buttonNamed("防蓝光模式");
        auto *green = buttonNamed("豆沙绿护眼");
        check(!blue->isChecked() && !green->isChecked(), "new profiles start with both effects off");
        buttonNamed("强度 4 档")->click();
        blue->click();
        green->click();
        check(activeStrength == 4 && greenActive, "changing the switches applies both effects immediately");
        app.quit();
    });
    runMainWindow(app, false);
    check(activeStrength == 0 && !greenActive, "exit restores the original screen colors");

    QTimer::singleShot(0, &app, [&] {
        const auto timed = timedScreenshotDefaults(QSettings{});
        check(timed.mode == TimedScreenshotOptions::Delayed && timed.delaySeconds == 17 &&
                  timed.intervalSeconds == 3 && timed.count == 8,
              "screenshot timing preferences persist and feed the next capture");
        check(panelControl<QComboBox>("全屏截图范围")->currentIndex() == 1 &&
                  panelControl<QComboBox>("全屏录制范围")->currentIndex() == 1 &&
                  panelControl<QComboBox>("录制分辨率")->currentIndex() == 0,
              "full-screen scopes and recording resolution survive a restart");
        check(!panelControl<QCheckBox>("系统声音")->isChecked() && panelControl<QCheckBox>("麦克风")->isChecked(),
              "audio settings confirmed in recording preparation are restored");
        buttonNamed("取消提醒 重启测试提醒")->click();
        check(buttonNamed("防蓝光模式")->isChecked() && buttonNamed("豆沙绿护眼")->isChecked(),
              "tray startup restores both enabled switches");
        check(activeStrength == 4 && greenActive, "tray startup applies both effects and the saved strength immediately");
        app.quit();
    });
    runMainWindow(app, true);

    rejectNextGamma = true;
    QTimer::singleShot(0, &app, [&] {
        check(!rejectNextGamma && activeStrength == 0 && buttonNamed("防蓝光模式")->isChecked(),
              "an unavailable display does not clear the saved switch at startup");
        QTimer::singleShot(1300, &app, [&] {
            check(activeStrength == 4, "startup retries after the display becomes ready");
            buttonNamed("恢复原色")->click();
            check(activeStrength == 0 && !greenActive, "restore original colors turns both effects off");
            app.quit();
        });
    });
    runMainWindow(app, true);

    QTimer::singleShot(0, &app, [&] {
        check(!buttonNamed("防蓝光模式")->isChecked() && !buttonNamed("豆沙绿护眼")->isChecked() &&
                  activeStrength == 0 && !greenActive,
              "tray startup keeps both effects off after restoring the original colors");
        app.quit();
    });
    runMainWindow(app, true);
    puts("PASS: screenshot and recording preferences, reminders, and eye protection survive a restart");
}
