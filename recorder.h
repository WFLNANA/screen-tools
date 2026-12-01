#pragma once
#include "audio.h"
#include <QtCore>
#include <functional>
#include <memory>
class Recorder : public QObject
{
    QProcess proc;
    QTimer deadline;
    void *job = nullptr;
    QString dir, ffmpeg;
    QJsonObject info;
    QByteArray lines, tail;
    std::vector<std::unique_ptr<AudioTrack>> tracks;
    bool live = false, firstFrame = false, finishing = false, stopping = false;
    void save();
    void readLog();
    void finished(int, QProcess::ExitStatus);
    void mux();
    void end(QString path, QString message);
    void launch(QStringList args);

  public:
    QStringList warnings;
    std::function<void(QString)> status;
    std::function<void(QString, QString)> done;
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder();
    void start(QRect region, bool speaker, bool mic, const QString &output);
    void stop();
    void recover(QString session);
    bool busy() const
    {
        return live;
    }
    bool capturing() const
    {
        return live && !finishing && !stopping;
    }
    bool ready() const
    {
        return firstFrame && capturing();
    }
};
