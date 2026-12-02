#include "panelstyle.h"
#include "preview.h"
#include <cstdio>
#include <cstdlib>

static bool waitFor(const std::function<bool()> &condition, int timeout = 4000)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (!condition())
    {
        if (elapsed.elapsed() >= timeout)
            return false;
        QEventLoop wait;
        QTimer::singleShot(25, &wait, &QEventLoop::quit);
        wait.exec();
    }
    return true;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setQuitOnLastWindowClosed(false);
    auto check = [](bool ok, const char *reason) {
        if (!ok)
        {
            fprintf(stderr, "FAIL: %s\n", reason);
            std::exit(1);
        }
    };

    QTemporaryDir temporary;
    check(temporary.isValid(), "preview fixture directory");
    const QString path = temporary.filePath("录屏_播放器测试.mp4");
    QProcess ffmpeg;
    ffmpeg.start(app.applicationDirPath() + "/ffmpeg.exe",
                 {"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=24",
                  "-t", "6", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-movflags", "+faststart", path});
    check(ffmpeg.waitForFinished(12000) && ffmpeg.exitCode() == 0 && QFileInfo(path).size() > 0, "preview MP4 fixture");

    for (const bool dark : {false, true})
    {
        PanelStyle::setTheme(dark);
        QTimer openDialog, watchdog;
        QObject::connect(&watchdog, &QTimer::timeout, [&] { check(false, "recording preview dialog timed out"); });
        watchdog.start(20000);
        QObject::connect(&openDialog, &QTimer::timeout, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            openDialog.stop();
            auto *timeline = dialog->findChild<QSlider *>();
            auto *play = dialog->findChild<QPushButton *>("accent");
            auto *time = dialog->findChild<QLabel *>("previewTime");
            check(timeline && play && time, "recording preview controls");
            check(waitFor([&] { return play->isEnabled() && timeline->isEnabled() && time->text() == "0:00 / 0:06"; }),
                  "the finite duration is available before playback");

            auto sendMouse = [&](QEvent::Type type, int x) {
                const QPoint point(x, timeline->height() / 2);
                QMouseEvent event(type, QPointF(point), QPointF(timeline->mapToGlobal(point)),
                                  type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                  type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
                QApplication::sendEvent(timeline, &event);
            };
            auto sendKey = [&](int key) {
                QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
                QApplication::sendEvent(timeline, &event);
            };
            auto clickTimeline = [&](double fraction) {
                const int x = qRound(timeline->width() * fraction);
                sendMouse(QEvent::MouseButtonPress, x);
                sendMouse(QEvent::MouseButtonRelease, x);
            };

            clickTimeline(0.51);
            check(waitFor([&] { return time->text().startsWith("0:03"); }), "click seeks before playback");
            const int start = timeline->value();
            play->click();
            check(waitFor([&] { return play->text() == "暂停" && timeline->value() > start + 200; }),
                  "playing advances the timeline from the chosen position");
            play->click();
            check(waitFor([&] { return play->text() == "播放"; }), "pausing restores the play control");
            sendKey(Qt::Key_Home);
            check(waitFor([&] { return timeline->value() < 50 && time->text() == "0:00 / 0:06"; }),
                  "Home seeks to the start while paused");
            sendKey(Qt::Key_Right);
            check(waitFor([&] { return timeline->value() > timeline->maximum() / 8 &&
                                      timeline->value() < timeline->maximum() / 4; }),
                  "arrow keys seek in small increments");

            sendMouse(QEvent::MouseButtonPress, timeline->width() / 3);
            sendMouse(QEvent::MouseMove, timeline->width() * 4 / 5);
            check(timeline->isSliderDown() && time->text().startsWith("0:04"),
                  "dragging shows the target time before seeking");
            sendMouse(QEvent::MouseButtonRelease, timeline->width() * 4 / 5);
            check(waitFor([&] { return timeline->value() > timeline->maximum() * 3 / 4; }),
                  "releasing seeks to the chosen position");
            play->click();
            check(waitFor([&] { return play->text() == "重播" && time->text() == "0:06 / 0:06" &&
                                      timeline->value() == timeline->maximum(); }),
                  "playback ending shows the full timeline and replay control");
            play->click();
            check(waitFor([&] { return play->text() == "暂停" && timeline->value() < timeline->maximum() / 2; }),
                  "replay starts from the beginning");
            dialog->reject();
        });
        openDialog.start(50);
        previewRecording(path, nullptr);
    }

    const QString damagedPath = temporary.filePath("invalid.mp4");
    QFile damaged(damagedPath);
    check(damaged.open(QIODevice::WriteOnly) && damaged.write("invalid MP4", 11) == 11, "invalid preview fixture");
    damaged.close();
    QTimer::singleShot(150, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog != nullptr, "invalid preview still opens the dialog");
        check(waitFor([&] {
            for (auto *view : dialog->findChildren<QWidget *>())
                if (view->accessibleName() == "录像画面")
                    return view->accessibleDescription().contains("系统播放器");
            return false;
        }), "invalid media shows the system-player fallback");
        check(!dialog->findChild<QPushButton *>("accent")->isEnabled() &&
                  !dialog->findChild<QSlider *>()->isEnabled(),
              "invalid media disables playback and seeking");
        dialog->reject();
    });
    previewRecording(damagedPath, nullptr);
    puts("Recording preview duration, playback, seeking, replay and error fallback passed.");
}
