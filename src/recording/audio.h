#pragma once
#include <QtCore>
#include <atomic>
#include <future>
#include <thread>
struct AudioFormat
{
    QString format, error;
    int rate = 0, channels = 0;
};
qint64 clock100ns();
class AudioTrack
{
    std::atomic_bool stopRequested{false};
    std::atomic_bool muted{false};
    bool playback = false;
    std::thread worker;
    QString issue;
    std::atomic_bool failed{false};

  public:
    AudioFormat start(bool loopback, QString file, qint64 origin);
    QString stop();
    bool systemAudio() const
    {
        return playback;
    }
    void setMuted(bool value)
    {
        muted.store(value);
    }
    QString error() const
    {
        return failed.load() ? issue : QString();
    }
    ~AudioTrack()
    {
        stop();
    }
};
