#pragma once
#include "monitorlayout.h"
#include <QHash>
#include <QObject>
#include <functional>

class DesktopTile;
class QWidget;

class DesktopMetrics final : public QObject
{
  public:
    explicit DesktopMetrics(QWidget *panel);
    ~DesktopMetrics() override;
    void present(bool enabled);
    void sample(const SystemSample &sample, qint64 now);
    void configure(int page = 0);
    void select(int index);
    void changeStyle(int style);
    void unlock();
    bool through() const;
    bool needsGpuSensors() const;
    bool needsDetails() const { return editing || enabled || preview; }
    const Monitor::Layout &layout() const { return state; }
    std::function<void()> optionsChanged;
    std::function<void(bool)> toggle;
    std::function<void()> sensorDemandChanged;

  private:
    friend class DesktopTile;
    void render();
    void commit();
    void hideTile(const QString &id);
    void menu(const QString &id, QPoint at);
    std::function<void()> geometryChanged;
    void resized(const QString &id, int scale, QScreen *screen, QRect geometry, bool done);
    void moved(const QString &id, QScreen *screen, QRect geometry);
    QWidget *owner;
    Monitor::View view;
    Monitor::Layout state = Monitor::loadLayout();
    QHash<QString, DesktopTile *> tiles;
    bool enabled = false, editing = false, preview = false;
};
