#include "desktopmetrics.h"
#include "monitoreditor.h"
#include "ui/panelstyle.h"
#include <windows.h>

namespace
{
// Windows composition effects are optional. Resolve the entry point at runtime so
// machines without it can still use the translucent painted surface.
bool nativeBlur(WId id, bool enabled)
{
    struct AccentPolicy
    {
        int state, flags;
        DWORD color;
        int animation;
    } policy{enabled ? 3 : 0, 0, 0, 0};
    struct Attribute
    {
        int id;
        void *value;
        SIZE_T size;
    } data{19, &policy, sizeof(policy)}; // WCA_ACCENT_POLICY
    using SetAttribute = BOOL(WINAPI *)(HWND, Attribute *);
    static auto apply = reinterpret_cast<SetAttribute>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    return apply && apply(reinterpret_cast<HWND>(id), &data);
}

Qt::CursorShape cursorFor(Qt::Edges edges)
{
    if (!edges)
        return Qt::OpenHandCursor;
    if (!(edges & (Qt::LeftEdge | Qt::RightEdge)))
        return Qt::SizeVerCursor;
    if (!(edges & (Qt::TopEdge | Qt::BottomEdge)))
        return Qt::SizeHorCursor;
    return edges.testFlag(Qt::LeftEdge) == edges.testFlag(Qt::TopEdge) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
}
} // namespace

class DesktopTile final : public QWidget
{
    DesktopMetrics &host;
    QString id;
    Monitor::Options options;
    int style = 0;
    bool dragging = false;
    QPoint offset;
    Qt::Edges resizing;
    QRect initial;
    QPoint press;
    WId blurred = 0;

    QPainterPath surface;
    QPoint grip;

    void syncSurface()
    {
        const auto natural = host.view.extent(options, style);
        const auto transform =
            QTransform::fromScale(width() / double(natural.width()), height() / double(natural.height()));
        surface = transform.map(host.view.silhouette(options, style));
        const auto panels = surface.toSubpathPolygons();
        if (panels.isEmpty())
            return;
        // The last row of tiles can be shorter than the others. Keep the handle on a visible tile.
        const auto last = panels.constLast().boundingRect();
        grip = last.bottomRight().toPoint() - QPoint(7, 7);
        while (!surface.contains(grip) && grip.x() > last.center().x() && grip.y() > last.center().y())
            grip -= QPoint(1, 1);
        if (!options.blur)
        {
            if (blurred)
            {
                nativeBlur(winId(), false);
                clearMask();
                blurred = 0;
            }
            return;
        }
        if (!isVisible())
            return;
        if (blurred != winId())
        {
            if (!nativeBlur(winId(), true))
                return;
            blurred = winId();
        }
        QRegion region;
        for (const auto &polygon : panels)
            region |= QRegion(polygon.toPolygon());
        if (mask() != region)
            setMask(region);
    }

    Qt::Edges hitTest(QPoint point) const
    {
        if (QRect(grip - QPoint(13, 13), QSize(21, 21)).contains(point))
            return Qt::RightEdge | Qt::BottomEdge;
        const auto bounds = surface.boundingRect();
        const double x = qMin(point.x() - bounds.left(), bounds.right() - 1 - point.x());
        const double y = qMin(point.y() - bounds.top(), bounds.bottom() - 1 - point.y());
        const bool corner = x < 17 && y < 17;
        Qt::Edges edges;
        if (x < 6 || corner)
            edges |= point.x() < width() / 2 ? Qt::LeftEdge : Qt::RightEdge;
        if (y < 6 || corner)
            edges |= point.y() < height() / 2 ? Qt::TopEdge : Qt::BottomEdge;
        return edges;
    }

    void resizeFromPointer(QPoint point, bool done)
    {
        const auto delta = point - press;
        auto *screen = QGuiApplication::screenAt(initial.center());
        if (!screen)
            return;
        const auto natural = host.view.extent(options, style);
        const int dx = resizing.testFlag(Qt::LeftEdge) ? -delta.x() : delta.x();
        const int dy = resizing.testFlag(Qt::TopEdge) ? -delta.y() : delta.y();
        const bool horizontal = resizing & (Qt::LeftEdge | Qt::RightEdge);
        const bool vertical = resizing & (Qt::TopEdge | Qt::BottomEdge);
        // Project the pointer motion onto the diagonal for proportional corner dragging.
        const auto w = horizontal ? double(natural.width()) : 0.;
        const auto h = vertical ? double(natural.height()) : 0.;
        const double factor = ((initial.width() + dx) * w + (initial.height() + dy) * h) / (w * w + h * h);
        const int scale = qBound(65, qRound(factor * 100.), 200);
        QRect next(initial.topLeft(), natural * (scale / 100.));
        if (resizing.testFlag(Qt::LeftEdge))
            next.moveRight(initial.right());
        if (resizing.testFlag(Qt::TopEdge))
            next.moveBottom(initial.bottom());
        host.resized(id, scale, screen, next, done);
    }

    QScreen *target(QPoint topLeft) const
    {
        auto *s = QGuiApplication::screenAt(topLeft + rect().center());
        if (!s)
            s = QGuiApplication::screenAt(topLeft);
        return s ? s : QGuiApplication::primaryScreen();
    }

    QPoint position(QPoint desired) const
    {
        auto *s = target(desired);
        if (!s)
            return desired;
        const auto area = s->availableGeometry();
        auto align = [this](int value, int low, int high) {
            if (options.snap)
            {
                if (qAbs(value - low) <= 16)
                    return low;
                if (qAbs(value - high) <= 16)
                    return high;
            }
            return dragging ? value : qBound(low, value, qMax(low, high));
        };
        return {align(desired.x(), area.left(), area.right() + 1 - width()),
                align(desired.y(), area.top(), area.bottom() + 1 - height())};
    }

  public:
    DesktopTile(DesktopMetrics &manager, QString key)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint), host(manager), id(key)
    {
        setObjectName("desktopMetrics");
        setProperty("widgetId", id);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_QuitOnClose, false);
        setCursor(Qt::OpenHandCursor);
        setMouseTracking(true);
        setToolTip("拖动中间移动，拖动边缘或四角缩放，右键自定义挂件");
    }
    void showSpec(const Monitor::WidgetSpec &w, bool shown)
    {
        options = w.options;
        style = w.style;
        setWindowTitle("简助手 · " + w.name);
        setWindowFlag(Qt::WindowTransparentForInput, options.through);
        setWindowFlag(Qt::WindowStaysOnTopHint, options.pinned);
        setWindowOpacity(options.opacity / 100.);
        if (!dragging)
        {
            const auto r = w.bounds(host.view);
            if (!r.isEmpty())
            {
                setFixedSize(r.size());
                move(r.topLeft());
            }
        }
        setVisible(shown && w.visible);
        syncSurface();
        refresh();
    }
    void refresh()
    {
        if (isVisible())
        {
            setAccessibleName(host.view.summary(options));
            update();
        }
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        auto size = host.view.extent(options, style);
        p.save();
        p.scale(width() / double(size.width()), height() / double(size.height()));
        host.view.paint(p, options, style);
        p.restore();
        if (options.through)
            return;
        // A layered window ignores input on completely transparent pixels.
        p.save();
        p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
        p.setPen(QPen(QColor(0, 0, 0, 1), 7));
        p.drawRect(rect().adjusted(3, 3, -3, -3));
        if (options.backgroundOpacity == 0)
            p.fillPath(surface, QColor(0, 0, 0, 3));
        p.restore();
        if (underMouse() || resizing)
        {
            const auto colors = Monitor::colors(options);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(colors.muted, 1.6, Qt::SolidLine, Qt::RoundCap));
            for (int length : {5, 10})
                p.drawLine(grip - QPoint(length, 0), grip - QPoint(0, length));
        }
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
        {
            resizing = hitTest(e->position().toPoint());
            if (resizing)
            {
                press = e->globalPosition().toPoint();
                initial = geometry();
                setCursor(cursorFor(resizing));
                return;
            }
            dragging = true;
            offset = e->globalPosition().toPoint() - pos();
            setCursor(Qt::ClosedHandCursor);
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (resizing && e->buttons().testFlag(Qt::LeftButton))
            resizeFromPointer(e->globalPosition().toPoint(), false);
        else if (dragging && e->buttons().testFlag(Qt::LeftButton))
            move(position(e->globalPosition().toPoint() - offset));
        else
            setCursor(cursorFor(hitTest(e->position().toPoint())));
    }
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (resizing && e->button() == Qt::LeftButton)
        {
            resizeFromPointer(e->globalPosition().toPoint(), true);
            resizing = {};
            setCursor(cursorFor(hitTest(e->position().toPoint())));
            update();
            return;
        }
        if (dragging && e->button() == Qt::LeftButton)
        {
            dragging = false;
            setCursor(Qt::OpenHandCursor);
            auto *screen = target(pos());
            move(position(pos()));
            if (screen)
                host.moved(id, screen, geometry());
        }
    }
    void contextMenuEvent(QContextMenuEvent *e) override
    {
        if (!host.editing)
            host.menu(id, e->globalPos());
    }
    void closeEvent(QCloseEvent *e) override
    {
        if (host.editing)
        {
            e->ignore();
            return;
        }
        if (!QCoreApplication::closingDown())
            host.hideTile(id);
        e->accept();
    }
};

DesktopMetrics::DesktopMetrics(QWidget *panel) : owner(panel)
{
    auto watch = [this](QScreen *s) {
        connect(s, &QScreen::availableGeometryChanged, this, [this] { render(); });
        connect(s, &QScreen::geometryChanged, this, [this] { render(); });
    };
    for (auto *s : QGuiApplication::screens())
        watch(s);
    connect(qApp, &QGuiApplication::screenAdded, this, [this, watch](QScreen *s) {
        watch(s);
        render();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this,
            [this] { QTimer::singleShot(0, this, &DesktopMetrics::render); });
    render();
}

DesktopMetrics::~DesktopMetrics()
{
    qDeleteAll(tiles);
}

void DesktopMetrics::render()
{
    for (auto it = state.arrangements.cbegin(); it != state.arrangements.cend(); ++it)
        state.arrange(view, it.key(), it.value());
    for (auto it = tiles.begin(); it != tiles.end();)
    {
        if (state.index(it.key()) >= 0)
        {
            ++it;
            continue;
        }
        it.value()->hide();
        // Keep original windows until the editor closes so Cancel restores them.
        if (editing)
            ++it;
        else
        {
            it.value()->deleteLater();
            it = tiles.erase(it);
        }
    }
    const auto displayed = state.forConnectedScreens(view);
    for (auto &spec : displayed.widgets)
    {
        auto *&tile = tiles[spec.id];
        if (!tile)
            tile = new DesktopTile(*this, spec.id);
        tile->showSpec(spec, enabled || preview);
    }
    if (sensorDemandChanged)
        sensorDemandChanged();
}

bool DesktopMetrics::needsGpuSensors() const
{
    // The editor shows live readings for every available metric, including unselected ones.
    if (editing)
        return true;
    if (!enabled)
        return false;
    for (const auto &widget : state.widgets)
    {
        const auto &items = widget.options.items;
        if (widget.visible && (items.contains(Monitor::Temperature) || items.contains(Monitor::Power) ||
                               items.contains(Monitor::Fan) || items.contains(Monitor::GpuClock)))
            return true;
    }
    return false;
}

void DesktopMetrics::present(bool on)
{
    enabled = on;
    render();
}

void DesktopMetrics::sample(const SystemSample &s, qint64 now)
{
    view.append(s, now);
    for (auto *tile : std::as_const(tiles))
        tile->refresh();
}

void DesktopMetrics::commit()
{
    render();
    if (!editing)
    {
        Monitor::saveLayout(state);
        optionsChanged();
    }
}

void DesktopMetrics::configure(int page)
{
    if (editing)
        return;
    const auto before = state;
    auto profiles = Monitor::loadProfiles();
    bool show = enabled;
    editing = true;
    if (sensorDemandChanged)
        sensorDemandChanged();
    const bool accepted = Monitor::editOptions(
        owner, view, state, profiles, show, page,
        [this](bool live) {
            preview = live;
            render();
        },
        geometryChanged);
    editing = preview = false;
    if (!accepted)
    {
        state = before;
        render();
        optionsChanged();
        return;
    }
    toggle(show);
    commit();
}

void DesktopMetrics::select(int index)
{
    if (index < 0 || index >= state.widgets.size() || index == state.current)
        return;
    state.current = index;
    commit();
}

void DesktopMetrics::changeStyle(int style)
{
    state.active().style = style;
    commit();
}

void DesktopMetrics::resized(const QString &id, int scale, QScreen *screen, QRect geometry, bool done)
{
    const auto index = state.index(id);
    if (index < 0)
        return;
    auto &spec = state.widgets[index];
    spec.options.scale = scale;
    if (Monitor::findScreen(spec.screen) && !state.arrangements.contains(spec.screen))
        spec.locate(screen, geometry);
    if (done)
        commit();
    else
        render();
    if (geometryChanged)
        geometryChanged();
}

void DesktopMetrics::moved(const QString &id, QScreen *s, QRect rect)
{
    int index = state.index(id);
    if (index < 0)
        return;
    if (state.forConnectedScreens(view).widgets.at(index).bounds(view) == rect)
        return;
    state.arrangements.remove(Monitor::screenKey(s));
    state.widgets[index].locate(s, rect);
    commit();
    if (geometryChanged)
        geometryChanged();
}

bool DesktopMetrics::through() const
{
    return state.active().options.through;
}

void DesktopMetrics::unlock()
{
    state.active().options.through = false;
    commit();
}

void DesktopMetrics::hideTile(const QString &id)
{
    auto index = state.index(id);
    if (index < 0)
        return;
    state.widgets[index].visible = false;
    if (std::none_of(state.widgets.cbegin(), state.widgets.cend(), [](auto &w) { return w.visible; }))
    {
        state.widgets[index].visible = true;
        toggle(false);
    }
    commit();
}

void DesktopMetrics::menu(const QString &id, QPoint at)
{
    QMenu menu;
    PanelStyle::styleMenu(menu);
    auto *custom = menu.addAction("自定义桌面监控…");
    auto *duplicate = menu.addAction("复制此挂件");
    menu.addSeparator();
    auto check = [&](const QString &text, bool on) {
        auto *action = menu.addAction(text);
        action->setCheckable(true);
        action->setChecked(on);
        return action;
    };
    const auto spec = state.widgets.at(state.index(id));
    QList<QAction *> styles;
    for (const auto &name : Monitor::styleNames)
        styles << check(name, styles.size() == spec.style);
    menu.addSeparator();
    auto *pin = check("始终置顶", spec.options.pinned);
    auto *snap = check("贴边吸附", spec.options.snap);
    auto *through = check("鼠标穿透（在系统信息页解除）", spec.options.through);
    auto *hide = menu.addAction("隐藏此挂件");
    auto *choice = menu.exec(at);
    int index = state.index(id);
    if (!choice || index < 0)
        return;
    if (choice == hide)
    {
        hideTile(id);
        return;
    }
    state.current = index;
    if (choice == custom)
    {
        configure();
        return;
    }
    if (choice == duplicate)
        state.add(view, true);
    else if (styles.contains(choice))
        state.active().style = int(styles.indexOf(choice));
    else
    {
        auto &options = state.active().options;
        options.pinned = pin->isChecked();
        options.snap = snap->isChecked();
        options.through = through->isChecked();
    }
    commit();
}
