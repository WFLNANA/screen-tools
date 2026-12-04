#include "panelstyle.h"
#include <windows.h>

namespace PanelStyle
{
bool motionEnabled()
{
    BOOL enabled = TRUE;
    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) || enabled;
}

namespace
{
// A mouse-transparent layer paints just the tint. Editing, focus and hit testing stay with the native control.
class HoverLayer final : public QWidget
{
    QWidget *host;
    QAbstractItemView *view;
    QMenu *menu;
    QVariantAnimation transition;
    QRectF from, to, current;
    double fromOpacity = 0, toOpacity = 0, opacity = 0;
    bool suppressHoverUntilLeave = false;
    bool keyboardFocus = false;

    void clearHighlight()
    {
        transition.stop();
        opacity = toOpacity = 0;
        update();
    }

    void settle(double t)
    {
        current = QRectF(from.topLeft() + (to.topLeft() - from.topLeft()) * t,
                         from.size() + (to.size() - from.size()) * t);
        opacity = fromOpacity + (toOpacity - fromOpacity) * t;
        update();
    }

    void highlight(QRectF area)
    {
        if (suppressHoverUntilLeave || host->objectName() == "toolCard" || host->objectName() == "pluginCardTarget")
            return;
        const double target = area.isEmpty() || !host->isEnabled() ? 0. : 1.;
        if (area.isEmpty())
            area = current;
        if (area == to && target == toOpacity)
            return;
        transition.stop();
        from = opacity > 0 ? current : area;
        to = area;
        fromOpacity = opacity;
        toOpacity = target;
        if (motionEnabled() && host->isVisible())
            transition.start();
        else
            settle(1.);
    }

    void trackRow(QPoint point)
    {
        // QAbstractScrollArea can scroll viewport children along with the pixels.
        // The tint always uses viewport coordinates, even with a stationary mouse.
        if (geometry() != host->rect())
            setGeometry(host->rect());
        const auto idx = view->indexAt(point);
        highlight(idx.isValid() && host->rect().contains(point) ? view->visualRect(idx) : QRect());
    }
    void trackPointer(QPoint point)
    {
        if (view)
            trackRow(point);
        else if (menu)
        {
            auto *action = menu->actionAt(point);
            highlight(action && action->isEnabled() && !action->isSeparator() ? menu->actionGeometry(action) : QRect());
        }
        else
            highlight(host->rect().contains(point) ? rect() : QRect());
    }

  public:
    HoverLayer(QWidget *w, QAbstractItemView *items, QMenu *m)
        : QWidget(w), host(w), view(items), menu(m)
    {
        setObjectName("deskHoverTint");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        setGeometry(w->rect());
        transition.setStartValue(0.);
        transition.setEndValue(1.);
        transition.setDuration(menu || view ? 145 : 115);
        transition.setEasingCurve(QEasingCurve::OutCubic);
        connect(&transition, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &v) { settle(v.toDouble()); });
        if (auto *button = qobject_cast<QToolButton *>(w); button && button->objectName() == "folderShortcut")
            connect(button, &QToolButton::clicked, this, [this, button] {
                suppressHoverUntilLeave = button->underMouse();
                clearHighlight();
            });
        if (menu)
            connect(menu, &QMenu::hovered, this, [this](QAction *action) {
                highlight(action->isEnabled() && !action->isSeparator() ? menu->actionGeometry(action) : QRect());
            });
        if (view)
        {
            view->setMouseTracking(true);
            host->setMouseTracking(true);
            for (auto *bar : {view->verticalScrollBar(), view->horizontalScrollBar()})
                connect(bar, &QScrollBar::valueChanged, this, [this] {
                    trackRow(host->mapFromGlobal(QCursor::pos()));
                }, Qt::QueuedConnection);
        }
        host->installEventFilter(this);
        show();
    }

    bool eventFilter(QObject *, QEvent *e) override
    {
        switch (e->type())
        {
        case QEvent::FocusIn:
            if (qobject_cast<QAbstractButton *>(host))
            {
                const auto reason = static_cast<QFocusEvent *>(e)->reason();
                keyboardFocus = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason ||
                                reason == Qt::ShortcutFocusReason;
                if (keyboardFocus)
                    raise();
                update();
            }
            break;
        case QEvent::FocusOut:
        case QEvent::MouseButtonPress:
            keyboardFocus = false;
            update();
            break;
        case QEvent::Resize:
            setGeometry(host->rect());
            if (!menu && !view && host->underMouse())
                highlight(rect());
            break;
        case QEvent::Enter:
            raise();
            trackPointer(static_cast<QEnterEvent *>(e)->position().toPoint());
            break;
        case QEvent::MouseMove:
            trackPointer(static_cast<QMouseEvent *>(e)->position().toPoint());
            break;
        case QEvent::EnabledChange:
            if (!host->isEnabled())
                highlight({});
            break;
        case QEvent::Leave:
            suppressHoverUntilLeave = false;
            highlight({});
            break;
        case QEvent::Hide:
            suppressHoverUntilLeave = false;
            clearHighlight();
            break;
        default: break;
        }
        return false;
    }

    void paintEvent(QPaintEvent *) override
    {
        if (!host->isEnabled() || (opacity <= 0 && !keyboardFocus))
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        if (opacity > 0)
        {
            const bool close = host->objectName() == "closeWindow";
            const ThemeTokens &t = tokens();
            QColor tint = close ? t.closeTint : t.hoverTint;
            tint.setAlphaF(opacity * (close ? .23 : menu || view ? t.hoverAlphaRow : t.hoverAlphaButton));
            const int radius = menu ? 4 : 8;
            p.setBrush(tint);
            p.drawRoundedRect(current.adjusted(1, 1, -1, -1), radius, radius);
        }
        if (keyboardFocus && host->hasFocus())
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(host->palette().color(QPalette::Link), 1.5));
            const int radius = host->objectName() == "toolCard" ? tokens().radiusCard - 2 : 6;
            p.drawRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), radius, radius);
        }
    }
};

class HoverInstaller final : public QObject
{
  public:
    using QObject::QObject;
    bool eventFilter(QObject *object, QEvent *event) override
    {
        const auto type = event->type();
        if (type != QEvent::Show && type != QEvent::FocusIn && type != QEvent::Enter)
            return false;
        auto *w = qobject_cast<QWidget *>(object);
        if (!w || w->property("deskHoverInstalled").toBool())
            return false;
        auto *view = qobject_cast<QAbstractItemView *>(w->parentWidget());
        if (view && (view->viewport() != w || !view->property("deskMotionRows").toBool()))
            view = nullptr;
        auto *menu = qobject_cast<QMenu *>(w);
        if (!menu && !view && !qobject_cast<QAbstractButton *>(w) && !qobject_cast<QComboBox *>(w) &&
            !qobject_cast<QAbstractSpinBox *>(w) && !qobject_cast<QKeySequenceEdit *>(w) &&
            !qobject_cast<QAbstractSlider *>(w))
            return false;
        if (w->property("deskHoverDelegated").toBool())
            return false;
        w->setProperty("deskHoverInstalled", true);
        auto *layer = new HoverLayer(w, view, menu);
        if (type != QEvent::Show)
            layer->eventFilter(w, event);
        return false;
    }
};
}

void installHoverMotion()
{
    if (!qApp->property("deskHoverMotion").toBool())
    {
        qApp->setProperty("deskHoverMotion", true);
        qApp->installEventFilter(new HoverInstaller(qApp));
    }
}
}
