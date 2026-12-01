#pragma once
#include <QtWidgets>
#include <optional>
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
};
DesktopFrame freezeDesktop();
std::optional<QRect> pickRegion(const DesktopFrame &frame);
void captureScreenshot(const DesktopFrame &frame, const QString &outputDirectory, bool fullScreen = false,
                       bool scrolling = false);
