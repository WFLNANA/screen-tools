#pragma once
#include "capture.h"
#include <functional>
bool validLongShotRegion(QRect region);
void runLongShot(const DesktopFrame &frame, QRect region, const QString &directory,
                 const std::function<void(QPainter &)> &annotate, const ExtractScreenshotText &extractText = {});
