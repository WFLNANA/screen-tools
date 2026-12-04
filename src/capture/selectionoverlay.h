#pragma once

#include <QList>
#include <QRect>
#include <memory>
#include <vector>

class QColor;
class QWidget;
struct MonitorTile;

class SelectionOverlay
{
  public:
    enum class Mode { Scrolling, Countdown };
    SelectionOverlay(const QList<MonitorTile> &monitors, QRect region, Mode mode);
    ~SelectionOverlay();

  private:
    std::vector<std::unique_ptr<QWidget>> surfaces;
    void add(const MonitorTile &tile, QRect area, const QColor &color, const char *name);
};
