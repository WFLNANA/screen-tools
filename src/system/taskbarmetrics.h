#pragma once
#include "systemsampler.h"
#include "taskbarmetricoptions.h"
#include <QThreadPool>
#include <QTimer>
#include <QWidget>
#include <windows.h>

class TaskbarMetrics final : public QWidget
{
  public:
    TaskbarMetrics();
    ~TaskbarMetrics() override;
    void setMetrics(QList<TaskMetric> items, TaskbarRows rows = TaskbarRows::Automatic,
                    TaskbarPosition position = TaskbarPosition::Default);
    void setSample(const SystemSample &value);

  protected:
    void paintEvent(QPaintEvent *) override;

  private:
    static void CALLBACK taskbarEvent(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child,
                                      DWORD thread, DWORD time);
    void watchTaskbar(HWND window);
    bool readTaskbarFrame();
    void positionOnTaskbar();
    void applyLayout(QList<QRect> occupied);
    QThreadPool locator;
    QTimer layoutRefresh, layoutChanged;
    HWND taskbar = nullptr;
    HWINEVENTHOOK taskbarHook = nullptr;
    QRect taskbarArea;
    UINT taskbarDpi = 0;
    quint64 layoutGeneration = 0;
    QList<TaskMetric> metrics;
    SystemSample sample;
    bool locating = false;
    bool locateAgain = false;
    bool allowMeters = true;
    TaskbarRows rowPreference = TaskbarRows::Automatic;
    TaskbarPosition positionPreference = TaskbarPosition::Default;
    TaskbarRows layoutRows = TaskbarRows::Single;
    QFont displayFont;
};
