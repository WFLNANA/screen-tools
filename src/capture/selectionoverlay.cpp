#include "selectionoverlay.h"
#include "capture.h"
#include "ui/panelstyle.h"
#include <windows.h>

namespace
{
class SelectionSurface final : public QWidget
{
    const QColor fill;

  public:
    SelectionSurface(const QColor &color, const char *name, QScreen *screen)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                               Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput |
                               Qt::NoDropShadowWindowHint),
          fill(color)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setObjectName(name);
        setScreen(screen);
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), fill);
    }
};
}

SelectionOverlay::~SelectionOverlay() = default;

void SelectionOverlay::add(const MonitorTile &tile, QRect area, const QColor &color, const char *name)
{
    area = area.intersected(tile.physical);
    if (area.isEmpty())
        return;
    auto surface = std::make_unique<SelectionSurface>(color, name, tile.screen);
    const auto hwnd = reinterpret_cast<HWND>(surface->winId());
    const auto position = [&] {
        SetWindowPos(hwnd, HWND_TOPMOST, area.x(), area.y(), area.width(), area.height(), SWP_NOACTIVATE);
    };
    position();
    surface->show();
    // Windows can adjust the first mapped bounds of a frameless tool window.
    position();
    surfaces.push_back(std::move(surface));
}

SelectionOverlay::SelectionOverlay(const QList<MonitorTile> &monitors, QRect region, Mode mode)
{
    const bool scrolling = mode == Mode::Scrolling;
    if (scrolling)
        for (const auto &tile : monitors)
        {
            const QRect screen = tile.physical;
            const QRect hole = screen.intersected(region);
            if (hole.isEmpty())
            {
                add(tile, screen, selectionShade, "longShotShade");
                continue;
            }
            // Leave the region clear for the live BitBlt reads.
            for (const QRect shade : {QRect(screen.left(), screen.top(), screen.width(), hole.top() - screen.top()),
                                      QRect(screen.left(), hole.bottom() + 1, screen.width(), screen.bottom() - hole.bottom()),
                                      QRect(screen.left(), hole.top(), hole.left() - screen.left(), hole.height()),
                                      QRect(hole.right() + 1, hole.top(), screen.right() - hole.right(), hole.height())})
                add(tile, shade, selectionShade, "longShotShade");
        }
    for (const auto &tile : monitors)
    {
        const int line = qMax(2, qRound(2 * tile.screen->devicePixelRatio()));
        const auto bounds = scrolling ? region.adjusted(-line, -line, line, line) : region;
        const int h = qMin(line, bounds.height());
        const int w = qMin(line, bounds.width());
        const auto color = PanelStyle::tokens().overlayEdge;
        const auto name = scrolling ? "longShotEdge" : "timedScreenshotOutline";
        for (const QRect edge : {QRect(bounds.left(), bounds.top(), bounds.width(), h),
                                 QRect(bounds.left(), bounds.bottom() - h + 1, bounds.width(), h),
                                 QRect(bounds.left(), scrolling ? region.top() : bounds.top(), w,
                                       scrolling ? region.height() : bounds.height()),
                                 QRect(bounds.right() - w + 1, scrolling ? region.top() : bounds.top(), w,
                                       scrolling ? region.height() : bounds.height())})
            add(tile, edge, color, name);
    }
}
