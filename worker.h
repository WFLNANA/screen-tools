#pragma once
#include <QtCore>
#include <functional>
int recordingWorker(QCoreApplication &app);
class RecordingClient : public QObject
{
    QProcess worker;
    QByteArray buffered;
    bool live = false, canStop = false, hasFrame = false;
    void begin(QJsonObject command);
    void consume();

  public:
    QStringList warnings;
    std::function<void(QString)> status;
    std::function<void(QString, QString)> done;
    RecordingClient();
    void start(QRect r, bool speaker, bool mic, const QString &output);
    void stop();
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
