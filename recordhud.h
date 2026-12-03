#pragma once
#include <QtWidgets>
#include <array>
#include <functional>
#include <memory>

struct RecordingOptions
{
    QDateTime startAt;
    qint64 durationMs = 0;
    bool speaker = false, microphone = false;
};

class RecordHud final : public QWidget
{
  public:
    RecordHud();
    void prepare(const QRect &physicalRegion, bool speaker, bool microphone, std::function<void(RecordingOptions)> start,
                 std::function<void()> cancel, QSize outputSize = {});
    void beginScheduled(const QRect &physicalRegion, const RecordingOptions &options);
    void cancelPreparation();
    bool preparing() const;
    void updateRecording(bool ready, bool paused, bool canStop, const QString &message);
    void setRecordingTime(const QString &value);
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
    QLabel *dot, *time, *mode, *scheduleError;
    QPushButton *speaker, *mic, *start, *cancel, *pause, *stop;
    QWidget *timing;
    QComboBox *startMode, *durationMode;
    QDateTimeEdit *startAt;
    QSpinBox *minutes;
    QTimer countdown;
    QLabel pointerBadge;
    QTimer followPointer;
    void positionPointerBadge();
    bool badgeExcluded = false;
    RecordingOptions options;
    int secondsLeft = 0;
    QPoint drag;
    bool exclusionVerified = false;
    QRect recordedArea;
    std::array<std::unique_ptr<QWidget>, 4> edges;
    std::function<void(RecordingOptions)> begin;
    std::function<void()> cancelled;
    void confirmPreparation();
    void updateTimingFields();
    void enterRecording();
    void styleControls();
    void dock();
    void showControls(bool preparation);
    void positionBorder(const QRect &region);
};
