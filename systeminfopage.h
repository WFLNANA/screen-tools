#pragma once
#include <QScrollArea>
#include <QElapsedTimer>
#include <array>
#include <functional>

class SamplingThread;
class QBoxLayout;
class QLabel;
class QPushButton;
class LevelMeter;
class Sparkline;
class QVariantAnimation;

class SystemInfoPage final : public QScrollArea
{
  public:
    explicit SystemInfoPage(QWidget *parent);
    ~SystemInfoPage() override;
    void setSamplingEnabled(bool enabled);
    std::function<void(const struct SystemSample &)> sampleReady;

  protected:
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

  private:
    void syncSampling();
    void arrangeCards();
    void display(const struct SystemSample &sample);
    QBoxLayout *metrics, *lower;
    QLabel *networkDetail;
    std::array<QLabel *, 3> readings, details;
    std::array<LevelMeter *, 3> meters;
    std::array<QLabel *, 2> speeds;
    std::array<Sparkline *, 5> charts;
    SamplingThread *worker = nullptr;
    bool samplingEnabled = false, hasReading = false;
    quint64 samplingGeneration = 0;
    QElapsedTimer clock;
    QVariantAnimation *chartMotion;
};
