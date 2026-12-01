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
    QString sessionRoot, outputName;
    QStringList segments;
    int segmentIndex = 0;
    QRect region;
    QString resolutionFilter;
    bool useSpeaker = false, useMic = false, pauseRequested = false, resumePending = false;
    bool speakerMuted = false, micMuted = false, includeAudio = false;
    bool closingSegment = false, joining = false, recovering = false;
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
    void startSegment();
    void closeSegment();
    void completeSegment();
    void joinSegments();
    void publish(QString file);
    void recoverNext();

  public:
    QStringList warnings;
    std::function<void(QString)> status;
    std::function<void(QString, QString)> done;
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder();
    void start(QRect region, bool speaker, bool mic, const QString &output, const QString &resolution = {});
    void stop();
    void setPaused(bool pause);
    void setSources(bool speaker, bool microphone);
    bool paused() const
    {
        return pauseRequested;
    }
    void recover(QString session);
    bool busy() const
    {
        return live;
    }
    bool capturing() const
    {
        return live && !stopping && !recovering && !joining;
    }
    bool ready() const
    {
        return firstFrame && capturing() && !closingSegment && !finishing && !pauseRequested;
    }
};
