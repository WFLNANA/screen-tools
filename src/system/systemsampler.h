#pragma once
#include <QString>
#include <QtTypes>
#include <memory>

struct SystemSample
{
    double cpu = -1, gpu = -1, memory = -1;
    double download = -1, upload = -1;
    quint64 usedBytes = 0, totalBytes = 0;
    double cpuMHz = -1, gpu3d = -1, gpuEncode = -1, gpuDecode = -1;
    double gpuDedicated = -1, gpuShared = -1;
    double temperature = -1, watts = -1, fan = -1, gpuMHz = -1;
    double diskRead = -1, diskWrite = -1, diskBusy = -1;
    double driveFree = -1, driveTotal = -1;
    double battery = -1, uptime = -1;
    QString networkDetail, adapters, cpuName, gpuName, drive, power, sensorName;
    int cores = 0, threads = 0;
    quint64 dedicatedCapacity = 0;
    bool warmingUp = true, gpuPending = false, gpuSensorsRequested = false;
};

class SystemSampler
{
  public:
    SystemSampler();
    ~SystemSampler();
    // Each level includes the readings from the previous level.
    enum class Mode { Basic, Graphics, Desktop, Sensors };
    SystemSample read(Mode mode = Mode::Sensors);

  private:
    struct Data;
    std::unique_ptr<Data> d;
};
