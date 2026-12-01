#pragma once
#include "systemsampler.h"
#include <QThreadPool>
#include <QWidget>
#include <array>

enum class TaskMetric { Download, Upload, Cpu, Memory, Gpu };
enum class TaskbarRows { Automatic = 0, Single = 1, Double = 2 };
enum class TaskbarPosition { Default = 0, Left = 1, Right = 2 };
struct TaskMetricOption
{
    TaskMetric id;
    const char *key, *label;
    bool enabledByDefault;
};
inline constexpr std::array<TaskMetricOption, 5> taskMetricOptions{{
    {TaskMetric::Download, "download", "下载", true},
    {TaskMetric::Upload, "upload", "上传", true},
    {TaskMetric::Cpu, "cpu", "CPU", true},
    {TaskMetric::Memory, "memory", "内存", false},
    {TaskMetric::Gpu, "gpu", "GPU", false}
}};

class TaskbarMetrics final : public QWidget
{
  public:
    TaskbarMetrics();
    ~TaskbarMetrics() override;
    void setMetrics(QList<TaskMetric> items, TaskbarRows rows = TaskbarRows::Automatic,
                    TaskbarPosition position = TaskbarPosition::Default);
    void setSample(const SystemSample &value);

  protected:
    void paintEvent(QPaintEvent *) override;

  private:
    void positionOnTaskbar();
    QThreadPool locator;
    QList<TaskMetric> metrics;
    SystemSample sample;
    bool locating = false;
    bool allowMeters = true;
    TaskbarRows rowPreference = TaskbarRows::Automatic;
    TaskbarPosition positionPreference = TaskbarPosition::Default;
    TaskbarRows layoutRows = TaskbarRows::Single;
    QFont displayFont;
};
