#pragma once
#include <QString>
#include <QtTypes>
#include <memory>

struct SystemSample
{
    double cpu = -1, gpu = -1, memory = -1;
    double download = -1, upload = -1;
    quint64 usedBytes = 0, totalBytes = 0;
    QString networkDetail;
    bool warmingUp = true;
};

class SystemSampler
{
  public:
    SystemSampler();
    ~SystemSampler();
    SystemSample read();

  private:
    struct Data;
    std::unique_ptr<Data> d;
};
