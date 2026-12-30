#pragma once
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
struct SystemSample;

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
    std::function<void(const SystemSample &)> sampleReady;

  protected:
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

  private:
    DesktopMetrics *desktop;
    QCheckBox *desktopSwitch;
    QComboBox *desktopStyle;
    void syncDesktop();
    void syncSampling();
    void arrangeCards();
    void display(const SystemSample &sample);
    QBoxLayout *metrics, *lower;
    QLabel *networkDetail;
    std::array<QLabel *, 3> readings, details;
    std::array<SystemCharts::LevelMeter *, 3> meters;
    std::array<QLabel *, 2> speeds;
    std::array<SystemCharts::Sparkline *, 5> charts;
    SamplingThread *worker = nullptr;
    bool samplingEnabled = false, hasReading = false;
    quint64 samplingGeneration = 0;
    QElapsedTimer clock;
    QVariantAnimation *chartMotion;
};
