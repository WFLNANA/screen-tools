#include "monitorlayout.h"
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <algorithm>

namespace Monitor
{
QString screenKey(const QScreen *s)
{
    const QString serial = s->serialNumber().trimmed();
    if (serial.isEmpty() || serial == "0")
        return s->name();
    return s->manufacturer() + "/" + s->model() + "/" + serial;
}

QScreen *findScreen(const QString &key)
{
    for (auto *s : QGuiApplication::screens())
        if (screenKey(s) == key)
            return s;
    return nullptr;
}

QRect WidgetSpec::bounds(const View &view) const
{
    auto *target = findScreen(screen);
    if (!target)
        target = QGuiApplication::primaryScreen();
    if (!target)
        return {};
    const QRect area = target->availableGeometry();
    auto size = view.extent(options, style) * (options.scale / 100.);
    if (size.width() > area.width() || size.height() > area.height())
        size.scale(area.size(), Qt::KeepAspectRatio);
    const int dx = area.width() - size.width(), dy = area.height() - size.height();
    return {area.topLeft() + QPoint(qBound(0, right ? dx - offset.x() : offset.x(), dx),
                                    qBound(0, bottom ? dy - offset.y() : offset.y(), dy)),
            size};
}

void WidgetSpec::locate(QScreen *target, QRect rect)
{
    screen = screenKey(target);
    auto area = target->availableGeometry();
    right = options.snap && area.right() == rect.right();
    bottom = options.snap && area.bottom() == rect.bottom();
    offset = {right ? 0 : rect.left() - area.left(), bottom ? 0 : rect.top() - area.top()};
}

int Layout::index(const QString &id) const
{
    for (int i = 0; i < widgets.size(); ++i)
        if (widgets[i].id == id)
            return i;
    return -1;
}

void Layout::add(const View &view, bool duplicate)
{
    WidgetSpec w;
    if (duplicate)
    {
        w = active();
        w.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        w.visible = true;
        w.name = active().name + " 副本";
    }
    else
    {
        w.name = QString("挂件 %1").arg(widgets.size() + 1);
        w.screen = active().screen;
        w.style = Tiles;
        w.options.items = {Gpu, Dedicated, Temperature, Power};
    }
    auto *target = findScreen(w.screen);
    if (!target)
        target = QGuiApplication::primaryScreen();
    place(view, w, target);
    widgets.append(w);
    current = int(widgets.size()) - 1;
}

Layout Layout::forConnectedScreens(const View &view) const
{
    // Disconnected widgets get temporary positions. Keep the user's assignments for reconnection.
    Layout displayed = *this;
    auto *primary = QGuiApplication::primaryScreen();
    if (primary)
        for (int i = 0; i < widgets.size(); ++i)
            if (!findScreen(widgets.at(i).screen))
                displayed.place(view, displayed.widgets[i], primary);
    return displayed;
}

void Layout::place(const View &view, WidgetSpec &w, QScreen *target) const
{
    if (!target)
        return;
    w.screen = screenKey(target);
    const auto area = target->availableGeometry();
    const auto preferred = w.bounds(view);
    const auto size = preferred.size();
    // Prefer free space below the last widget before starting another column.
    QList<int> xs{area.right() + 1 - size.width() - 24}, ys{area.top() + 24};
    QList<QRect> occupied;
    for (auto &other : widgets)
        if (other.id != w.id && other.visible && other.screen == w.screen)
        {
            auto r = other.bounds(view);
            occupied << r.adjusted(-10, -10, 10, 10);
            xs << r.left() - size.width() - 12;
            ys << r.bottom() + 13;
        }
    auto freeSpace = [&](const QRect &r) {
        return area.contains(r) &&
               std::none_of(occupied.cbegin(), occupied.cend(), [&](const QRect &prev) { return prev.intersects(r); });
    };
    if (freeSpace(preferred))
        return;
    for (auto x : xs)
        for (auto y : ys)
        {
            QRect r(QPoint(x, y), size);
            if (freeSpace(r))
            {
                w.locate(target, r);
                return;
            }
        }
    w.locate(target, preferred.translated(32, 32));
}

void Layout::arrange(const View &view, const QString &key, bool horizontal)
{
    auto *target = findScreen(key);
    if (!target)
        return;
    const QRect area = target->availableGeometry();
    const int limit = horizontal ? area.width() : area.height();
    int across = 0, along = 0, thick = 0;
    for (auto &w : widgets)
    {
        if (!w.visible || w.screen != key)
            continue;
        const auto size = w.bounds(view).size();
        int length = horizontal ? size.width() : size.height();
        if (along && along + length > limit)
        {
            along = 0;
            across += thick + 12;
            thick = 0;
        }
        w.right = !horizontal;
        w.bottom = false;
        w.offset = horizontal ? QPoint(along, across) : QPoint(across, along);
        along += length + 12;
        thick = qMax(thick, horizontal ? size.height() : size.width());
    }
}

namespace
{
Layout read(QSettings &s)
{
    Layout result;
    for (const auto &screen : s.value("horizontal").toStringList())
        result.arrangements.insert(screen, true);
    for (const auto &screen : s.value("vertical").toStringList())
        result.arrangements.insert(screen, false);
    int count = s.beginReadArray("widgets");
    for (int i = 0; i < count; ++i)
    {
        s.setArrayIndex(i);
        WidgetSpec w;
        const QString id = s.value("id").toString();
        if (!id.isEmpty() && result.index(id) < 0)
            w.id = id;
        w.name = s.value("name", QString("挂件 %1").arg(i + 1)).toString();
        w.screen = s.value("screen").toString();
        w.offset = s.value("offset").toPoint();
        w.right = s.value("right").toBool();
        w.bottom = s.value("bottom").toBool();
        w.visible = s.value("shown", true).toBool();
        w.style = qBound(0, s.value("style", 1).toInt(), int(styleNames.size() - 1));
        w.options = Options::read(s);
        result.widgets.append(w);
    }
    s.endArray();
    if (!result.widgets.isEmpty())
    {
        result.current = qBound(0, s.value("current").toInt(), count - 1);
        if (std::none_of(result.widgets.cbegin(), result.widgets.cend(), [](const auto &w) { return w.visible; }))
            result.active().visible = true;
    }
    return result;
}

void write(QSettings &s, const Layout &layout)
{
    s.setValue("current", layout.current);
    s.setValue("horizontal", QStringList(layout.arrangements.keys(true)));
    s.setValue("vertical", QStringList(layout.arrangements.keys(false)));
    s.beginWriteArray("widgets", int(layout.widgets.size()));
    int i = 0;
    for (const auto &w : layout.widgets)
    {
        s.setArrayIndex(i++);
        s.setValue("id", w.id);
        s.setValue("name", w.name);
        s.setValue("screen", w.screen);
        s.setValue("offset", w.offset);
        s.setValue("right", w.right);
        s.setValue("bottom", w.bottom);
        s.setValue("shown", w.visible);
        s.setValue("style", w.style);
        w.options.write(s);
    }
    s.endArray();
}
} // namespace

Layout loadLayout()
{
    QSettings s;
    s.beginGroup("monitor/desktop");
    auto layout = read(s);
    if (layout.widgets.isEmpty())
    {
        WidgetSpec w;
        w.name = "挂件 1";
        w.style = qBound(0, s.value("style", 1).toInt(), int(styleNames.size() - 1));
        w.options = Options::read(s);
        w.screen = screenKey(QGuiApplication::primaryScreen());
        if (s.contains("pos"))
        {
            const QPoint pos = s.value("pos").toPoint();
            if (auto *target = QGuiApplication::screenAt(pos))
                w.locate(target, QRect(pos, View{}.extent(w.options, w.style) * (w.options.scale / 100.)));
        }
        layout.widgets.append(w);
    }
    return layout;
}

void saveLayout(const Layout &layout)
{
    QSettings s;
    s.beginGroup("monitor/desktop");
    write(s, layout);
    // Keep the last selected widget readable by single-widget releases.
    auto &w = layout.active();
    w.options.write(s);
    s.setValue("style", w.style);
    s.setValue("pos", w.bounds(View{}).topLeft());
}

Profiles loadProfiles()
{
    Profiles profiles;
    QSettings s;
    int count = s.beginReadArray("monitor/profiles");
    for (int i = 0; i < count; ++i)
    {
        s.setArrayIndex(i);
        auto layout = read(s);
        if (!layout.widgets.isEmpty())
            profiles.insert(s.value("name").toString(), layout);
    }
    s.endArray();
    return profiles;
}

void saveProfiles(const Profiles &profiles)
{
    QSettings s;
    s.beginWriteArray("monitor/profiles", int(profiles.size()));
    int i = 0;
    for (auto it = profiles.cbegin(); it != profiles.cend(); ++it)
    {
        s.setArrayIndex(i++);
        s.setValue("name", it.key());
        write(s, it.value());
    }
    s.endArray();
}
} // namespace Monitor
