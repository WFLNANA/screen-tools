#include "capture.h"
#include "recorder.h"
#include "recordresolution.h"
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
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    try
    {
        const QSize source4kPlus(4096, 2304);
        for (const auto &preset : recordResolutions)
            require(preset.encodedSize(source4kPlus) == (preset.limit.isEmpty() ? source4kPlus : preset.limit),
                    "resolution preset bounds");
        require(recordResolution("unknown").encodedSize(source4kPlus) == QSize(1920, 1080), "legacy resolution");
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
        r.start(sample, false, false, dir);
        QTimer::singleShot(3900, &r, &Recorder::stop);
        QTimer::singleShot(30000, &session, &QEventLoop::quit);
        session.exec();
        if (saved.isEmpty())
            throw std::runtime_error(message.toStdString());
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
