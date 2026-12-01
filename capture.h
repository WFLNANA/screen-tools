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
void editScreenshot(QImage image, QString outputDirectory, QWidget *parent);
