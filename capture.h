#pragma once
#include <QtWidgets>
#include <functional>
#include <optional>
inline const QColor selectionShade(10, 16, 28, 122);

struct MonitorTile
{
    QScreen *screen;
    QRect physical;
};
struct DesktopFrame
{
    QImage image;
    QRect bounds;
    QList<MonitorTile> monitors;
    QList<QRect> windows;
    QRect foregroundWindow;
};
DesktopFrame freezeDesktop();
std::optional<QRect> pickRegion(const DesktopFrame &frame);
using ExtractScreenshotText = std::function<void(QImage, QWidget &)>;
void captureScreenshot(const DesktopFrame &frame, const QString &outputDirectory, bool fullScreen = false,
                       bool scrolling = false, const ExtractScreenshotText &extractText = {});
