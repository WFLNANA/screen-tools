#pragma once
#include <QtCore>
#include <functional>
int recordingWorker(QCoreApplication &app);
class RecordingClient : public QObject
{
    QProcess worker;
    QByteArray buffered;
    bool live = false, canStop = false, hasFrame = false, holding = false, stopSent = false;
    void begin(QJsonObject command);
    void consume();

  public:
    QStringList warnings;
    std::function<void(QString)> status;
    std::function<void(QString, QString)> done;
    RecordingClient();
    void start(QRect r, bool speaker, bool mic, const QString &output, const QString &resolution = {});
    void stop();
    void setPaused(bool pause);
    void setSources(bool speaker, bool microphone);
    bool paused() const
    {
        return live && holding;
    }
    void recover(QString session);
    bool busy() const
    {
        return live;
    }
    bool ready() const
    {
        return live && hasFrame && canStop;
    }
    bool capturing() const
    {
        return live && canStop;
    }
};
