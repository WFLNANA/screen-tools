#pragma once
#include <QtCore>
#include <atomic>
#include <thread>
#include <future>
struct AudioFormat { QString format,error; int rate=0,channels=0; };
qint64 clock100ns();
class AudioTrack {
    std::atomic_bool stopRequested{false};
    std::thread worker;
    QString issue;
public:
    AudioFormat start(bool loopback,QString file,qint64 origin);
    QString stop();
    ~AudioTrack(){stop();}
};

