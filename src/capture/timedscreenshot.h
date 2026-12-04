#pragma once

#include "displayselection.h"
#include <QTimer>
#include <functional>
#include <memory>

class QSettings;
class QThread;
class QVBoxLayout;
struct MonitorTile;

struct TimedScreenshotOptions
{
    enum Mode { Burst, Delayed };
    static constexpr int maximumInterval = 3600, minimumCount = 2, maximumCount = 999, maximumDelay = 300;
    Mode mode = Burst;
    int intervalSeconds = 2;
    int count = 5;
    int delaySeconds = 3;
};

TimedScreenshotOptions timedScreenshotDefaults(const QSettings &settings);
void addTimedScreenshotDefaults(QVBoxLayout &modeLayout, QVBoxLayout &delayLayout,
                                QVBoxLayout &burstLayout, QSettings &settings);

class TimedScreenshot final : public QObject
{
  public:
    explicit TimedScreenshot(QWidget &owner);
    ~TimedScreenshot() override;

    bool busy() const;
    QString status() const;
    void startBurst(QRect region, QList<DesktopDisplay> displays, const QString &destination,
                    const TimedScreenshotOptions &options);
    void startDelay(const QRect &area, const QList<MonitorTile> &monitors, int seconds,
                    std::function<void()> onTimeout);
    void cancel(const QString &reason = {});

    std::function<void()> changed;
    std::function<void(const QString &message, const QString &directory, bool warning)> completed;

  private:
    struct Batch;
    struct Delay;
    QWidget &owner;
    QTimer timer;
    QTimer countdownRefresh;
    std::unique_ptr<Batch> batch;
    std::unique_ptr<Delay> delayed;
    QThread *writer = nullptr;

    void next();
    int remainingSeconds() const;
    void finishBatch(const QString &message, bool warning = false);
    void saved(const QString &error);
};
