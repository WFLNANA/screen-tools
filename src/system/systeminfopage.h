#pragma once
#include "systemsampler.h"
#include <QScrollArea>
#include <QElapsedTimer>
#include <array>
#include <functional>

class SamplingThread;
class DesktopMetrics;
class QCheckBox;
class QComboBox;
class QBoxLayout;
class QLabel;
class QPushButton;
class QVariantAnimation;

namespace SystemCharts
{
class LevelMeter;
class Sparkline;
} // namespace SystemCharts

class SystemInfoPage final : public QScrollArea
{
  public:
    explicit SystemInfoPage(QWidget *parent);
    ~SystemInfoPage() override;
    void setSamplingEnabled(bool enabled);
    void setTaskbarGpu(bool enabled);
    std::function<void(const SystemSample &)> sampleReady;

  protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

  private:
    DesktopMetrics *desktop;
    QCheckBox *desktopSwitch;
    QComboBox *desktopStyle;
    void syncDesktop();
    void syncDemand();
    void syncSampling();
    void arrangeCards();
    SystemSample latest;
    void display(const SystemSample &sample);
    void updateLabels(const SystemSample &sample);
    QBoxLayout *metrics, *lower;
    QLabel *networkDetail;
    std::array<QLabel *, 3> readings, details;
    std::array<SystemCharts::LevelMeter *, 3> meters;
    std::array<QLabel *, 2> speeds;
    std::array<SystemCharts::Sparkline *, 5> charts;
    SamplingThread *worker = nullptr;
    bool samplingEnabled = false, hasReading = false;
    bool taskbarGpu = false, chartRequested = false;
    quint64 samplingGeneration = 0;
    QElapsedTimer clock;
    QVariantAnimation *chartMotion;
};
