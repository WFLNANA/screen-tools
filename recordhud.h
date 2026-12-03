#pragma once
#include <QtWidgets>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

struct RecordingOptions
{
    QDateTime startAt;
    qint64 durationMs = 0;
    bool speaker = false, microphone = false;
};

class RecordHud final : public QWidget
{
  public:
    explicit RecordHud(std::function<bool(WId)> captureExclusion = {});
    void prepare(const QRect &physicalRegion, bool speaker, bool microphone, std::function<void(RecordingOptions)> start,
                 std::function<void()> cancel, QSize outputSize = {}, bool fullScreen = false,
                 std::function<void()> dismissSelection = {});
    void updatePreparationRegion(const QRect &physicalRegion, QSize outputSize);
    void beginScheduled(const QRect &physicalRegion, const RecordingOptions &options, bool fullScreen = false);
    void cancelPreparation();
    bool preparing() const;
    void updateRecording(bool ready, bool paused, bool canStop, const QString &message);
    void setRecordingTime(const QString &value);
    void refreshTheme();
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
    QLabel *dot, *time, *mode, *scheduleError, *countdownNumber;
    QPushButton *speaker, *mic, *start, *cancel, *pause, *stop, *cancelCountdown;
    QWidget *controls, *timing, *countdownCard;
    QRadioButton *startNow, *scheduledStart;
    QRadioButton *unlimitedDuration, *limitedDuration;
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
    bool keepOutsideCapture = false;
    bool fullDesktop = false;
    QPoint fullScreenAnchor;
    QRect recordedArea;
    std::vector<std::unique_ptr<QWidget>> edges;
    std::function<void(RecordingOptions)> begin;
    std::function<void()> cancelled, dismissSelection;
    std::function<bool(WId)> captureExclusion;
    void confirmPreparation();
    void updateCountdownNumber();
    void updateTimingFields();
    void fitTimingControls();
    void enterRecording();
    void styleControls();
    void dock();
    void showControls(bool preparation);
    void setRecordingArea(const QRect &region, bool fullScreen);
    void setPreparationSize(QSize outputSize);
    void positionBorder(const QRect &region);
};

struct DesktopFrame;
struct PreparedRecordingRegion
{
    QRect area;
    RecordingOptions options;
};
std::optional<PreparedRecordingRegion> prepareRecordingRegion(const DesktopFrame &frame, RecordHud &hud,
                                                             bool speaker, bool microphone, const QString &resolution);
