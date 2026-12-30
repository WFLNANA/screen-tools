#pragma once
#include "monitorview.h"
#include <QMap>
#include <QRect>
#include <QUuid>

class QScreen;

namespace Monitor
{
QString screenKey(const QScreen *screen);
QScreen *findScreen(const QString &key);

struct WidgetSpec
{
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString name, screen;
    QPoint offset{24, 24};
    bool right = true, bottom = false, visible = true;
    int style = Gauges;
    Options options;
    QRect bounds(const View &view) const;
    void locate(QScreen *target, QRect rect);
};

struct Layout
{
    QList<WidgetSpec> widgets;
    int current = 0;
    QMap<QString, bool> arrangements; // Screen key to horizontal (true) or vertical (false).
    WidgetSpec &active() { return widgets[current]; }
    const WidgetSpec &active() const { return widgets.at(current); }
    int index(const QString &id) const;
    void add(const View &view, bool duplicate);
    void place(const View &view, WidgetSpec &widget, QScreen *screen) const;
    Layout forConnectedScreens(const View &view) const;
    void arrange(const View &view, const QString &key, bool horizontal);
};
using Profiles = QMap<QString, Layout>;
Layout loadLayout();
void saveLayout(const Layout &layout);
Profiles loadProfiles();
void saveProfiles(const Profiles &profiles);
} // namespace Monitor
