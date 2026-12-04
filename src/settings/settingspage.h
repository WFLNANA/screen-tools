#pragma once

#include "system/taskbarmetricoptions.h"
#include <QtWidgets>
#include <array>
#include <functional>
#include <utility>

class SettingsPage final : public QObject
{
  public:
    enum Shortcut { CaptureShortcut = 1, RecordShortcut, PinShortcut, ColorShortcut, ShortcutCount = ColorShortcut };

  private:
    QSettings &cfg;
    WId window;
    std::array<int, ShortcutCount> registrations{};
    std::array<QKeySequence, ShortcutCount> sequences;
    std::array<QPushButton *, ShortcutCount> editors{};
    int listening = -1;
    QButtonGroup *themeStyle, *colorMode, *glowMode;
    QComboBox *repeat, *shutdownMode;
    QWidget *opacityRow, *colorOptions, *glowOptions;
    QSlider *opacity;
    QLabel *opacityValue;
    QCheckBox *startup;
    QCheckBox *monitor;
    QComboBox *taskbarRows;
    QComboBox *taskbarPosition;
    QList<QPushButton *> metricButtons;
    void applyMonitorSettings();
    QDateTimeEdit *when;
    QLabel *keyStatus, *powerStatus;
    QPushButton *arm, *cancel;
    QPointer<QMessageBox> warning;
    QDateTime warningEnds;
    QString scheduleMessage;
    std::function<void()> refreshTheme, refreshBadges;
    std::function<bool()> busy;
    std::function<void(QString)> notify;
    std::function<void()> powerOff;
    void applyShortcut(int index, const QKeySequence &sequence, bool save);
    void finishShortcutEdit();
    void showShortcut(int index);
    bool eventFilter(QObject *target, QEvent *event) override;
    void armSchedule();
    void updateScheduleView();
    void dismissCountdown();
    void report(QString text);

  public:
    SettingsPage(QVBoxLayout *layout, QVBoxLayout *healthLayout, QSettings &settings, WId handle, QObject *parent,
                 std::function<void()> themeChanged, std::function<void()> keysChanged, std::function<bool()> recording,
                 std::function<void(QString)> notification, QString startupKey = {});
    ~SettingsPage();
    void restore();
    std::function<void(bool, QList<TaskMetric>, TaskbarRows, TaskbarPosition)> monitorChanged;
    QString shortcutText(int action) const;
    int actionForRegistration(int id) const;
    bool captureRegisteredShortcut(int action);
    void updateTheme();
    void tick(QDateTime now);
    static QDateTime nextDaily(const QDateTime &now, QTime time);
    void setPowerAction(std::function<void()> action)
    {
        powerOff = std::move(action);
    }
};
