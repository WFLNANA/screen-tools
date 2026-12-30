#include "capture/capture.h"
#include "recording/recorder.h"
#include "recording/recordresolution.h"
#include "recording/worker.h"
#include <cstring>
#include <cmath>
#include <cstdio>
#include <dwmapi.h>
#include <stdexcept>
#include <windows.h>
static void require(bool b, const char *msg)
{
    if (!b)
        throw std::runtime_error(msg);
}
static void wait(int ms)
{
    QEventLoop e;
    QTimer::singleShot(ms, &e, &QEventLoop::quit);
    e.exec();
}
int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc == 2 && std::strcmp(argv[1], "--record-worker") == 0)
    {
        QCoreApplication workerApp(argc, argv);
        return recordingWorker(workerApp);
    }
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    try
    {
        const QSize source4kPlus(4096, 2304);
        for (const auto &preset : recordResolutions)
            require(preset.encodedSize(source4kPlus) == (preset.limit.isEmpty() ? source4kPlus : preset.limit),
                    "resolution preset bounds");
        require(recordResolution("unknown").encodedSize(source4kPlus) == QSize(1920, 1080), "unknown resolution falls back to 1080p");
        require(recordResolution("720p").encodedSize({1001, 601}) == QSize(1002, 602), "pad odd native dimensions");
        require(recordResolution("720p").encodedSize({900, 1600}) == QSize(406, 720), "portrait aspect ratio");
        QString dir = QString::fromLocal8Bit(argv[1]);
        QDir().mkpath(dir);
        QWidget chart(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
        chart.setStyleSheet("background:#28694d;");
        chart.resize(260, 160);
        chart.move(QGuiApplication::primaryScreen()->geometry().center() - QPoint(130, 80));
        chart.show();
        chart.raise();
        wait(450);
        DwmFlush();
        RECT rect;
        GetWindowRect(reinterpret_cast<HWND>(chart.winId()), &rect);
        QRect sample(rect.left + 10, rect.top + 10, 160, 96);
        auto f = freezeDesktop();
        auto img = f.image.copy(sample.translated(-f.bounds.topLeft()));
        require(img.pixelColor(80, 48) == QColor("#28694d"), "test chart pixel mismatch");
        require(img.save(dir + "/chart.png"), "cannot save PNG");
        require(QImage(dir + "/chart.png") == img, "PNG round trip mismatch");
        QTimer::singleShot(100, [] {
            auto *w = QApplication::activeWindow();
            if (w)
            {
                QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, {});
                QApplication::sendEvent(w, &esc);
            }
        });
        require(!pickRegion(f), "selection cancel failed");
        DwmFlush();
        Recorder r;
        QString saved, message;
        QEventLoop session;
        r.done = [&](QString p, QString m) {
            saved = p;
            message = m;
            session.quit();
        };
        r.status = [](QString x) { fprintf(stderr, "%s\n", x.toUtf8().constData()); };
        RecordingClient masked;
        masked.done = r.done;
        masked.status = r.status;
        // Simulate an unselected middle display within the captured bounding rectangle.
        masked.start(sample, false, false, dir, {}, 0, {{53, 0, 54, sample.height()}});
        QTimer::singleShot(3900, &masked, &RecordingClient::stop);
        QTimer::singleShot(30000, &session, &QEventLoop::quit);
        session.exec();
        if (saved.isEmpty())
            throw std::runtime_error(message.toStdString());
        QProcess frame;
        frame.start(QCoreApplication::applicationDirPath() + "/ffmpeg.exe",
                    {"-hide_banner", "-loglevel", "error", "-i", saved, "-frames:v", "1", "-c:v", "png",
                     "-f", "image2pipe", "pipe:1"});
        require(frame.waitForFinished(10000) && frame.exitCode() == 0, "decode masked recording");
        const auto video = QImage::fromData(frame.readAllStandardOutput(), "PNG");
        require(video.size() == sample.size(), "masked recording keeps its canvas size");
        const auto middle = video.pixelColor(80, 48);
        require(middle.red() < 10 && middle.green() < 10 && middle.blue() < 10,
                "the unselected screen is black in the exported recording");
        require(video.pixelColor(25, 48).green() > 80 && video.pixelColor(135, 48).green() > 80,
                "both selected screens stay visible");
        for (const bool withPause : {false, true})
        {
            Recorder limited;
            QString timedFile;
            QEventLoop timedSession;
            QElapsedTimer sinceFirstFrame;
            const qint64 limitMs = withPause ? 4200 : 2200;
            qint64 elapsedWhilePaused = 0;
            bool resumed = false, stayedPaused = false;
            limited.status = [&](const QString &) {
                if (!withPause || !limited.ready() || sinceFirstFrame.isValid())
                    return;
                sinceFirstFrame.start();
                QTimer::singleShot(250, &limited, [&] {
                    limited.setPaused(true);
                    elapsedWhilePaused = limited.elapsedMs();
                });
                QTimer::singleShot(4650, &limited, [&] {
                    stayedPaused = limited.paused() && limited.elapsedMs() == elapsedWhilePaused;
                    resumed = true;
                    limited.setPaused(false);
                });
            };
            limited.done = [&](QString file, QString) {
                timedFile = file;
                timedSession.quit();
            };
            limited.start(sample, false, false, dir, {}, limitMs);
            QTimer::singleShot(20000, &timedSession, &QEventLoop::quit);
            timedSession.exec();
            require(!withPause || (resumed && stayedPaused), "a paused recording holds its remaining time");
            require(limited.automaticStop() && QFileInfo(timedFile).size() > 0,
                    "a limited recording stops and exports automatically");
            QProcess duration;
            duration.start(QCoreApplication::applicationDirPath() + "/ffmpeg.exe",
                {"-hide_banner", "-loglevel", "error", "-i", timedFile, "-map", "0:v:0", "-c", "copy", "-progress",
                 "pipe:1", "-f", "null", "-"});
            require(duration.waitForFinished(10000) && duration.exitCode() == 0, "read limited recording duration");
            auto timestamps = QRegularExpression("out_time_us=([0-9]+)")
                .globalMatch(QString::fromUtf8(duration.readAllStandardOutput()));
            qint64 videoMs = 0;
            while (timestamps.hasNext())
                videoMs = timestamps.next().captured(1).toLongLong() / 1000;
            require(videoMs >= limitMs - 250 && videoMs <= limitMs + 150, "export duration matches the limit");
        }
        chart.hide();
        printf("PNG and silent recording OK: %s\n", qPrintable(saved));
        // Supply known synthetic stereo tracks to the same recovery and mixing path.
        for (int count = 1; count <= 2; count++)
        {
            QString work = dir + QString("/.desk-recordings/synthetic%1").arg(count);
            QDir().mkpath(work);
            require(QFile::copy(saved, work + "/video.mkv"), "copy test video");
            QJsonArray tracks;
            for (int i = 0; i < count; i++)
            {
                QString name = i ? "mic.pcm" : "speaker.pcm";
                QFile file(work + "/" + name);
                require(file.open(QIODevice::WriteOnly), "create test audio");
                QByteArray pcm(48000 * 4 * 4, 0);
                for (int n = 0; n < 48000 * 4; n++)
                {
                    qint16 val = qint16(3200 * std::sin(2 * 3.141592653589793 * (i ? 880 : 440) * n / 48000));
                    memcpy(pcm.data() + 4 * n, &val, 2);
                    memcpy(pcm.data() + 4 * n + 2, &val, 2);
                }
                file.write(pcm);
                file.close();
                tracks.append(QJsonObject{{"file", name}, {"format", "s16le"}, {"channels", 2}, {"rate", 48000}});
            }
            QFile meta(work + "/session.json");
            meta.open(QIODevice::WriteOnly);
            meta.write(QJsonDocument(QJsonObject{{"version", 1},
                                                 {"output", QString("mix%1.mp4").arg(count)},
                                                 {"videoOffset", 0},
                                                 {"audio", tracks}})
                           .toJson());
            meta.close();
            QString first = saved;
            saved.clear();
            r.recover(work);
            QTimer::singleShot(20000, &session, &QEventLoop::quit);
            session.exec();
            require(!saved.isEmpty(), "audio export failed");
            saved = first;
        }
        puts("Single and dual audio recovery export OK");
        return 0;
    }
    catch (const std::exception &e)
    {
        fprintf(stderr, "FAIL %s\n", e.what());
        return 1;
    }
}
