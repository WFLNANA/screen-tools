#pragma once

#include "panelstyle.h"

namespace PanelStyle
{
// The mist is pre-diffused. No desktop grab, blur pass or animation timer is needed.
const QPixmap &mist(bool dark);
void paintGlassScene(QPainter &p, QRectF bounds, Glyph glyph, bool wide = false);
void paintLaunchArrow(QPainter &p, QPointF center, bool hot);
} // namespace PanelStyle
