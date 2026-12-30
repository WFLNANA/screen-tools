#pragma once
#include "panelstyle.h"

namespace PanelStyle
{
// Source rectangles use the original panorama coordinates, even when drawing a smaller cached image.
inline constexpr QSize landscapeSize(2526, 666);
QPixmap landscape(bool night, QSizeF targetPixels = landscapeSize);
void drawLandscape(QPainter &p, bool night, QRectF target, QRectF source);
void releaseLandscapes();
void paintFinder(QPainter &p, Glyph glyph, QPointF center, bool quick = false);
void paintShortcut(QPainter &p, QRect rect, QString shortcut);
QPushButton *sceneButton(Glyph glyph, const QString &name, const QString &detail, const QString &shortcut);
}
