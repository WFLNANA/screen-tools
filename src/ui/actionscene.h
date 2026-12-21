#pragma once
#include "panelstyle.h"

namespace PanelStyle
{
const QPixmap &landscape(bool night);
void paintFinder(QPainter &p, Glyph glyph, QPointF center, bool quick = false);
void paintShortcut(QPainter &p, QRect rect, QString shortcut);
QPushButton *sceneButton(Glyph glyph, const QString &name, const QString &detail, const QString &shortcut);
}
