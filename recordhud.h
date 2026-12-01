#pragma once
#include <QtWidgets>
#include <array>
#include <functional>
#include <memory>

class RecordHud final : public QWidget
{
  public:
    RecordHud();
    void prepare(const QRect &physicalRegion, bool speaker, bool microphone, std::function<void(bool, bool)> start,
                 std::function<void()> cancel, QSize outputSize = {});
    void cancelPreparation();
    bool preparing() const;
    void updateRecording(bool ready, bool paused, bool canStop, const QString &message);
    void finish();
    std::function<void()> togglePause, stopRequested;
    std::function<void(bool, bool)> sourcesChanged;

  protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool nativeEvent(const QByteArray &kind, void *message, qintptr *result) override;

  private:
    enum class Stage
    {
        Idle,
        Prepare,
        Countdown,
        Recording
    };
    Stage stage = Stage::Idle;
    QLabel *dot, *time, *mode;
    QPushButton *speaker, *mic, *start, *cancel, *pause, *stop;
    QTimer countdown, refresh;
    QLabel pointerBadge;
    QTimer followPointer;
    void positionPointerBadge();
    bool badgeExcluded = false;
    QElapsedTimer interval;
    qint64 accumulated = 0;
    int secondsLeft = 0;
    QPoint drag;
    bool exclusionVerified = false;
    QRect recordedArea;
    std::array<std::unique_ptr<QWidget>, 4> edges;
    std::function<void(bool, bool)> begin;
    std::function<void()> cancelled;
    void beginCountdown();
    void displayTime();
    void showControls(bool preparation);
    void positionBorder(const QRect &region);
};
