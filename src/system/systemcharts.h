#pragma once

#include <QList>
#include <QPointF>
#include <QWidget>

namespace SystemCharts
{
inline constexpr int resourceHistorySeconds = 30;
inline constexpr int networkHistorySeconds = 60;
inline constexpr int sampleIntervalMs = 1000;
enum Signal { Memory, Cpu, Gpu, Download, Upload };

class LevelMeter final : public QWidget
{
  public:
    explicit LevelMeter(Signal signal);
    void setReading(double value);

  protected:
    void paintEvent(QPaintEvent *event) override;

  private:
    Signal signal;
    double reading = -1;
};

class Sparkline final : public QWidget
{
  public:
    explicit Sparkline(Signal signal);
    void setProgress(double fraction);
    void append(double value, qint64 now);

  protected:
    void paintEvent(QPaintEvent *event) override;

  private:
    Signal signal;
    const int historyMs;
    QList<QPointF> samples; // monotonic milliseconds and measured value
    double previousScale = 100, scale = 100;
    double progress = 1;
};
} // namespace SystemCharts
