#pragma once
#include <QtWidgets>
#include <array>
#include <functional>
#include "taskbarmetrics.h"

class SettingsPage final : public QObject
{
    QSettings &cfg;
    WId window;
    std::array<int, 2> registrations{};
    std::array<QKeySequence, 2> sequences;
    std::array<QKeySequenceEdit *, 2> editors{};
    QComboBox *theme, *repeat;
    QCheckBox *startup;
    QCheckBox *monitor;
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
    void armSchedule();
    void updateScheduleView();
    void dismissCountdown();
    void report(QString text);

  public:
    SettingsPage(QVBoxLayout *layout, QSettings &settings, WId handle, QObject *parent,
                 std::function<void()> themeChanged, std::function<void()> keysChanged, std::function<bool()> recording,
                 std::function<void(QString)> notification, QString startupKey = {});
    ~SettingsPage();
    void restore();
    std::function<void(bool, QList<TaskMetric>)> monitorChanged;
    QString shortcutText(int action) const;
    int actionForRegistration(int id) const;
    bool editingShortcut() const;
    void updateTheme();
    void tick(QDateTime now);
    static QDateTime nextDaily(const QDateTime &now, QTime time);
    void setPowerAction(std::function<void()> action)
    {
        powerOff = std::move(action);
    }
};
