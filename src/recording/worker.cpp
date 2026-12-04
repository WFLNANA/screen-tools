#include "worker.h"
#include "recordclock.h"
#include "recorder.h"
#include <windows.h>

static QByteArray message(QJsonObject o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}
static void reply(QJsonObject obj)
{
    auto bytes = message(obj);
    DWORD wrote;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes.constData(), DWORD(bytes.size()), &wrote, nullptr);
}
int recordingWorker(QCoreApplication &app)
{
    Recorder engine;
    QTimer poll;
    QByteArray buffer;
    bool started = false;
    engine.status = [&](QString text) {
        reply({{"type", "status"},
               {"message", text},
               {"ready", engine.ready()},
               {"stop", engine.capturing()},
               {"paused", engine.paused()},
               {"elapsedMs", engine.elapsedMs()},
               {"automaticStop", engine.automaticStop()}});
    };
    engine.done = [&](QString path, QString note) {
        reply({{"type", "done"}, {"path", path}, {"message", note}, {"automaticStop", engine.automaticStop()}});
        app.quit();
    };
    QObject::connect(&poll, &QTimer::timeout, &app, [&] {
        auto h = GetStdHandle(STD_INPUT_HANDLE);
        DWORD n = 0;
        if (!PeekNamedPipe(h, nullptr, 0, nullptr, &n, nullptr))
        {
            poll.stop();
            if (engine.capturing())
                engine.stop();
            else if (!engine.busy())
                app.quit();
            return;
        }
        if (!n)
            return;
        QByteArray chunk(qMin<DWORD>(65536, n), Qt::Uninitialized);
        DWORD count = 0;
        if (!ReadFile(h, chunk.data(), DWORD(chunk.size()), &count, nullptr))
            return;
        buffer.append(chunk.constData(), count);
        while (buffer.contains('\n'))
        {
            auto p = buffer.indexOf('\n');
            auto cmd = QJsonDocument::fromJson(buffer.left(p)).object();
            buffer.remove(0, p + 1);
            try
            {
                if (cmd["op"] == "stop")
                {
                    engine.stop();
                    continue;
                }
                if (cmd["op"] == "pause" || cmd["op"] == "resume")
                {
                    engine.setPaused(cmd["op"] == "pause");
                    continue;
                }
                if (cmd["op"] == "sources")
                {
                    engine.setSources(cmd["speaker"].toBool(), cmd["mic"].toBool());
                    continue;
                }
                if (started)
                    continue;
                started = true;
                if (cmd["op"] == "recover")
                    engine.recover(cmd["path"].toString());
                else
                {
                    QList<QRect> masks;
                    const auto boxes = cmd["masks"].toArray();
                    for (const auto &box : boxes)
                    {
                        const auto coordinates = box.toArray();
                        masks.append(QRect(coordinates.at(0).toInt(), coordinates.at(1).toInt(),
                                           coordinates.at(2).toInt(), coordinates.at(3).toInt()));
                    }
                    engine.start(QRect(cmd["x"].toInt(), cmd["y"].toInt(), cmd["w"].toInt(), cmd["h"].toInt()),
                                 cmd["speaker"].toBool(), cmd["mic"].toBool(), cmd["path"].toString(),
                                 cmd["resolution"].toString(), cmd["durationMs"].toInteger(), masks);
                }
            }
            catch (const std::exception &e)
            {
                engine.done({}, QString::fromUtf8(e.what()));
            }
        }
    });
    poll.start(25);
    return app.exec();
}
RecordingClient::RecordingClient()
{
    connect(&worker, &QProcess::readyReadStandardOutput, this, &RecordingClient::consume);
    connect(&worker, &QProcess::errorOccurred, this, [this](auto e) {
        if (e == QProcess::FailedToStart)
        {
            live = false;
            if (done)
                done({}, "录屏进程启动失败：" + worker.errorString());
        }
    });
    connect(&worker, &QProcess::finished, this, [this] {
        consume();
        if (live)
        {
            live = false;
            if (done)
                done({}, "录屏进程已中断，可从录屏面板恢复录像。");
        }
    });
}
void RecordingClient::begin(QJsonObject cmd)
{
    if (live)
        return;
    if (worker.state() != QProcess::NotRunning)
        worker.waitForFinished(1000);
    live = true;
    hasFrame = holding = stopSent = false;
    stoppedAtLimit = false;
    durationMs = cmd["durationMs"].toInteger();
    elapsedAtStatus = 0;
    canStop = cmd["op"] == "start";
    buffered.clear();
    warnings.clear();
    worker.start(QCoreApplication::applicationFilePath(), {"--record-worker"});
    worker.write(message(cmd));
    if (status)
        status("正在准备录屏…");
}
void RecordingClient::start(QRect r, bool speaker, bool mic, const QString &output, const QString &resolution,
                            qint64 limitMs, const QList<QRect> &masks)
{
    QJsonArray boxes;
    for (const auto &mask : masks)
        boxes.append(QJsonArray{mask.x(), mask.y(), mask.width(), mask.height()});
    begin({{"op", "start"},
           {"x", r.x()},
           {"y", r.y()},
           {"w", r.width()},
           {"h", r.height()},
           {"speaker", speaker},
           {"mic", mic},
           {"resolution", resolution},
           {"durationMs", limitMs},
           {"masks", boxes},
           {"path", output}});
}
void RecordingClient::recover(QString path)
{
    begin({{"op", "recover"}, {"path", path}});
}
void RecordingClient::stop()
{
    if (!capturing())
        return;
    canStop = false;
    stopSent = true;
    worker.write(message({{"op", "stop"}}));
    if (status)
        status("正在保存录屏…");
}
void RecordingClient::setPaused(bool pause)
{
    if (!capturing() || (pause ? !ready() : !paused()))
        return;
    worker.write(message({{"op", pause ? "pause" : "resume"}}));
}
void RecordingClient::setSources(bool speaker, bool microphone)
{
    if (capturing())
        worker.write(message({{"op", "sources"}, {"speaker", speaker}, {"mic", microphone}}));
}
QString RecordingClient::timeText() const
{
    const auto elapsed = elapsedAtStatus + (ready() ? statusClock.elapsed() : 0);
    return recordingTimeText(elapsed, durationMs);
}
void RecordingClient::consume()
{
    buffered += worker.readAllStandardOutput();
    while (buffered.contains('\n'))
    {
        auto n = buffered.indexOf('\n');
        auto o = QJsonDocument::fromJson(buffered.left(n)).object();
        buffered.remove(0, n + 1);
        auto msg = o["message"].toString();
        if (o["type"] == "done")
        {
            live = false;
            canStop = hasFrame = false;
            stoppedAtLimit = o["automaticStop"].toBool();
            if (done)
                done(o["path"].toString(), msg);
        }
        else if (o["type"] == "status")
        {
            if (stopSent)
                continue;
            hasFrame = o["ready"].toBool();
            holding = o["paused"].toBool();
            canStop = o["stop"].toBool();
            elapsedAtStatus = o["elapsedMs"].toInteger();
            stoppedAtLimit = o["automaticStop"].toBool();
            statusClock.start();
            if (status)
                status(msg);
        }
    }
}
