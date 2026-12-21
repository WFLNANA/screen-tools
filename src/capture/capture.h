#pragma once
#include "displayselection.h"
#include "timedscreenshot.h"
#include <QtWidgets>
#include <functional>
#include <optional>
inline const QColor selectionShade(10, 16, 28, 122);

struct MonitorTile
{
    QScreen *screen;
    QRect physical;
};
struct DesktopWindow
{
    QRect bounds;
    quintptr handle;
    quint32 process;
    quint32 thread;
};
struct DesktopFrame
{
    QImage image;
    QRect bounds;
    QList<MonitorTile> monitors;
    QList<DesktopWindow> windows;
    QRect foregroundWindow;
};
DesktopFrame freezeDesktop(const QList<DesktopDisplay> &selected = {});
std::optional<QRect> pickRegion(const DesktopFrame &frame, const QString &hint = {});
QString saveScreenshotPng(const QImage &image, const QString &path);
using ExtractScreenshotText = std::function<void(QImage, QWidget &)>;
struct TimedScreenshotSelection
{
    QRect area;
    TimedScreenshotOptions options;
};
enum class CaptureStart { Edit, Timing, ExtractText };
std::optional<TimedScreenshotSelection> captureScreenshot(
    const DesktopFrame &frame, const QString &outputDirectory, bool fullScreen = false, bool scrolling = false,
    ExtractScreenshotText extractText = {}, const QRect &initialRegion = {},
    const std::optional<TimedScreenshotOptions> &timing = {}, CaptureStart start = CaptureStart::Edit);
