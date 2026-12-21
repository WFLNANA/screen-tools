#include "skyline.h"
#include "ui/panelstyle.h"
#include <algorithm>
#include <cmath>
#include <windows.h>

namespace
{
using Action = Skyline::Action;
constexpr int count = int(Action::Count);
// Stable setting keys, in the same order as the artwork strip.
struct Entry
{
    const char *key;
    const char *label;
};
constexpr Entry entries[] = {{"area", "区域截图"},   {"full", "全屏截图"},   {"long", "长截图"},
                             {"record", "录屏"},     {"panel", "工具面板"},  {"ocr", "提取文字"},
                             {"color", "取色"},      {"pin", "窗口置顶"},    {"memo", "备忘录"},
                             {"timed", "定时截图"},  {"folder", "保存目录"}, {"alarm", "闹钟"},
                             {"health", "健康助手"}, {"system", "系统信息"}, {"plugins", "插件中心"}};
static_assert(std::size(entries) == count);
constexpr std::array initial{Action::Area,    Action::Full,  Action::Long, Action::Record, Action::Panel,
                             Action::Extract, Action::Color, Action::Pin,  Action::Memo};
constexpr char orderKey[] = "skyline/order";
constexpr int edgeHeight = 7;
constexpr int openDuration = 330;
constexpr int closeDuration = 210;
} // namespace

Skyline::Skyline(QSettings &settings)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                           Qt::NoDropShadowWindowHint),
      cfg(settings), icons(":/themes/skyline-icons.png"), order(initial)
{
    setObjectName("skyline");
    setAccessibleName("顶部悬线");
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_QuitOnClose, false);
    setMouseTracking(true);
    const auto saved = cfg.value(orderKey).toStringList();
    if (saved.size() == slotsCount && saved.contains("panel") &&
        QSet<QString>(saved.begin(), saved.end()).size() == slotsCount)
    {
        Order parsed;
        int i = 0;
        for (const auto &key : saved)
        {
            const auto it = std::find_if(std::begin(entries), std::end(entries),
                                         [&](const Entry &entry) { return key == entry.key; });
            if (it == std::end(entries))
                break;
            parsed[i++] = Action(it - entries);
        }
        if (i == slotsCount)
            order = parsed;
    }
    watcher.setInterval(45);
    connect(&watcher, &QTimer::timeout, this, &Skyline::poll);
    leaveDelay.setSingleShot(true);
    leaveDelay.setInterval(300);
    connect(&leaveDelay, &QTimer::timeout, this, &Skyline::retract);
    animate.setInterval(16);
    animate.setTimerType(Qt::PreciseTimer);
    connect(&animate, &QTimer::timeout, this, &Skyline::advance);
    connect(&slide, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&slide, &QVariantAnimation::finished, this, [this] {
        if (slide.endValue().toReal() == 0)
            dismiss();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *s) {
        if (!current || current == s)
            dismiss();
    });
}

void Skyline::setRunning(bool enabled)
{
    if (enabled)
    {
        armed = true;
        watcher.start();
    }
    else
    {
        watcher.stop();
        dismiss();
    }
}

void Skyline::saveOrder()
{
    QStringList keys;
    for (Action a : order)
        keys.append(entries[int(a)].key);
    cfg.setValue(orderKey, keys);
}

void Skyline::dismiss()
{
    cancelDrag();
    leaveDelay.stop();
    animate.stop();
    slide.stop();
    hovered = Action::Count;
    armed = false;
    hide();
    current = nullptr;
}

void Skyline::poll()
{
    if (menuOpen)
        return;
    if ((blocked && blocked()) || QApplication::activePopupWidget() || QApplication::activeModalWidget())
    {
        if (isVisible())
            dismiss();
        return;
    }
    const auto pos = pointerPosition();
    auto *s = QGuiApplication::screenAt(pos);
    const int y = s ? pos.y() - s->geometry().top() : -1;
    const bool edge = y >= 0 && y < edgeHeight;
    if (!edge)
        armed = true;
    if (isVisible() && (GetAsyncKeyState(VK_ESCAPE) & 0x8000))
    {
        dismiss();
        return;
    }
    if (pressed != Action::Count)
    {
        if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000) && !(GetAsyncKeyState(VK_RBUTTON) & 0x8000) &&
            QWidget::mouseGrabber() != this)
            cancelDrag();
        return;
    }
    if (!s)
    {
        if (isVisible())
            dismiss();
        return;
    }
    if (edge && armed && (!isVisible() || s != current))
    {
        // A window being dragged to the top edge should still snap normally.
        if (GetAsyncKeyState(VK_LBUTTON) & 0x8000 || GetAsyncKeyState(VK_RBUTTON) & 0x8000)
            return;
        reveal(s);
        return;
    }
    if (!isVisible())
        return;
    if (!current || current != s || width() != s->geometry().width() || geometry().topLeft() != s->geometry().topLeft())
    {
        dismiss();
        return;
    }
    if (((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) &&
        tagAt(mapFromGlobal(pos)) == Action::Count)
    {
        dismiss();
        return;
    }
    if (y < depth + unit * 1.25 + 30)
    {
        leaveDelay.stop();
        if (slide.endValue().toReal() == 0)
            reveal(s);
    }
    else if (!leaveDelay.isActive() && slide.endValue().toReal() != 0)
        leaveDelay.start();
}

void Skyline::reveal(QScreen *s)
{
    const bool continuing = isVisible() && current == s;
    const qreal from = continuing ? slide.currentValue().toReal() : 0;
    if (!continuing && isVisible())
        dismiss();
    current = s;
    leaveDelay.stop();
    const auto rect = s->geometry();
    spacing = qMin(131., rect.width() / 10.5);
    span = qMin(rect.width() * .99, spacing * 10.05);
    depth = qBound(37., rect.width() * .042, 68.);
    unit = qMin(87., spacing * .756);
    setScreen(s);
    setGeometry(QRect(rect.topLeft(), QSize(rect.width(), qCeil(depth + unit * 1.4 + 52))));
    motion = PanelStyle::motionEnabled();
    for (int i = 0; i < slotsCount; ++i)
        tags[int(order[i])] = {target(i), 0, {}};
    frameTime.start();
    sinceOpen.start();
    slide.stop();
    slide.setStartValue(from);
    slide.setEndValue(1.);
    slide.setDuration(motion ? openDuration : 0);
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment({.18, .9}, {.27, 1.085}, {1, 1});
    slide.setEasingCurve(curve);
    slide.start();
    if (motion)
        animate.start();
    show();
    update();
}

void Skyline::retract()
{
    if (menuOpen || pressed != Action::Count)
        return;
    if (!motion)
    {
        dismiss();
        return;
    }
    const qreal from = slide.currentValue().toReal();
    slide.stop();
    slide.setStartValue(from);
    slide.setEndValue(0.);
    slide.setDuration(closeDuration);
    slide.setEasingCurve(QEasingCurve::InCubic);
    slide.start();
}

qreal Skyline::target(int i) const
{
    return width() * .5 + (i - 4) * spacing;
}

void Skyline::advance()
{
    const auto fraction = motion ? 1 - std::pow(.72, std::clamp<qint64>(frameTime.restart(), 6, 40) / 16.67) : 1.;
    bool moving = motion && sinceOpen.elapsed() < 600;
    for (int i = 0; i < slotsCount; ++i)
    {
        auto &tag = tags[int(order[i])];
        const auto delta = target(i) - tag.x;
        const auto lift = (hovered == order[i] ? 1. : 0.) - tag.hover;
        tag.x += delta * fraction;
        tag.hover += lift * fraction;
        if (std::abs(delta) > .06 || std::abs(lift) > .002)
            moving = true;
    }
    if (!moving)
        animate.stop();
    update();
}

void Skyline::hover(Action a)
{
    if (a == hovered)
        return;
    hovered = a;
    if (a == Action::Count)
        unsetCursor();
    else
        setCursor(Qt::PointingHandCursor);
    if (motion)
        animate.start();
    else
        advance();
}

qreal Skyline::cord(qreal x) const
{
    const qreal t = (x - width() * .5) * 2 / span;
    qreal y = depth - (depth + 3) * t * t;
    for (const auto &tag : tags)
        if (tag.hover > .002)
        {
            const auto diff = (x - tag.x) / (.83 * spacing);
            y += tag.hover * 7 * std::exp(-diff * diff);
        }
    return y;
}

void Skyline::paintEvent(QPaintEvent *)
{
    if (!current || !span)
        return;
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.translate(0, (slide.currentValue().toReal() - 1) * height());
    QPainterPath path;
    for (int i = 0; i <= 96; ++i)
    {
        const auto x = width() * .5 + span * (i / 96. - .5);
        if (i == 0)
            path.moveTo(x, cord(x));
        else
            path.lineTo(x, cord(x));
    }
    p.setPen(QPen(QColor(13, 55, 116, 51), 2.35));
    p.drawPath(path.translated(0, 1.6));
    p.setPen(QPen(QColor("#2e4562"), 1.7));
    p.drawPath(path);
    p.setPen(QPen(QColor(255, 255, 255, 112), .6));
    p.drawPath(path.translated(0, -.79));
    for (int i = 0; i < slotsCount; ++i)
        if (order[i] != pressed)
            paintTag(p, order[i], i);
    if (pressed != Action::Count)
        paintTag(p, pressed, int(std::find(order.begin(), order.end(), pressed) - order.begin()));
}

void Skyline::paintTag(QPainter &p, Action a, int slot)
{
    constexpr double tilt[] = {-3.5, 2, -2.5, 1.5, 0, -1.7, 2.8, -2, 3.4};
    auto &tag = tags[int(a)];
    bool hero = a == Action::Panel;
    const bool moving = dragging && a == pressed;
    const auto w = unit * (hero ? 1.1 : 1.);
    const auto h = unit * (hero ? 1.13 : 1.06);
    const qreal radius = unit * .205;
    const QRectF face(-w / 2, 10, w, h);
    const auto t = sinceOpen.elapsed();
    const auto swing = motion && t < 600 ? std::sin(t / 79.) * std::exp(-t / 195.) * (slot % 2 ? 4 : -4) : 0;
    const auto angle = tilt[slot] * (1 - tag.hover) + swing;
    const auto zoom = moving ? 1.12 : 1 + tag.hover * .108;
    p.save();
    if (moving)
        p.translate(dragPos.x(), qBound(6., dragPos.y() - unit * .52, depth + unit * .5));
    else
        p.translate(tag.x, cord(tag.x));
    p.rotate(moving ? 0 : angle);
    p.scale(zoom, zoom);
    tag.hit = p.worldTransform().mapRect(face.adjusted(-2, -13, 2, 2));

    // Feather the shadow in logical pixels so that it follows each individual swing.
    p.setPen(Qt::NoPen);
    for (int i = 14; i > 0; --i)
    {
        const auto d = i * .75;
        p.setBrush(QColor(14, 42, 85, 2 + (14 - i) / 2));
        p.drawRoundedRect(face.adjusted(-d, 6 - d, d, 6 + d + i * .43), radius + d, radius + d);
    }
    QLinearGradient fill(face.topLeft(), face.bottomRight());
    if (hero)
    {
        fill.setColorAt(0, QColor("#5997ff"));
        fill.setColorAt(.47, QColor("#3779ff"));
        fill.setColorAt(1, QColor("#174ee2"));
    }
    else
    {
        fill.setColorAt(0, Qt::white);
        fill.setColorAt(.6, QColor("#f7fafe"));
        fill.setColorAt(1, QColor("#eaf0fa"));
    }
    p.setBrush(fill);
    p.setPen(QPen(QColor(255, 255, 255, hero ? 130 : 210), .85));
    p.drawRoundedRect(face, radius, radius);
    const qreal size = unit * .46;
    const qreal labelY = face.bottom() - unit * (hero ? .26 : .235);
    const int cell = icons.height();
    p.drawImage(QRectF(-size / 2, labelY - unit * (hero ? .17 : .15) - size, size, size), icons,
                QRect(int(a) * cell, 0, cell, cell));
    QFont f = font();
    f.setPixelSize(qBound(10, qRound(unit * .155), 14));
    f.setWeight(hero ? QFont::DemiBold : QFont::Medium);
    p.setFont(f);
    p.setPen(hero ? QColor(Qt::white) : QColor("#222b3d"));
    p.drawText(QRectF(-w / 2, labelY - 10, w, 20), Qt::AlignCenter, entries[int(a)].label);

    p.setPen(Qt::NoPen);
    p.setBrush(hero ? QColor("#184692") : QColor("#697e9a"));
    p.drawEllipse(QPointF(0, 19.5), 5, 4.5);
    QLinearGradient hook(-3.5, 0, 3.5, 0);
    hook.setColorAt(0, QColor("#515c6c"));
    hook.setColorAt(.4, QColor("#f2f5f9"));
    hook.setColorAt(1, QColor("#50596b"));
    p.setBrush(hook);
    p.drawRoundedRect(QRectF(-3.5, -5, 7, 27), 3.5, 3.5);
    QLinearGradient link(0, -2, 0, 2);
    link.setColorAt(0, QColor("#f4f6fa"));
    link.setColorAt(1, QColor("#47566f"));
    p.setBrush(link);
    p.drawRoundedRect(QRectF(-6.5, -2, 13, 4), 2, 2);
    p.restore();
}

Skyline::Action Skyline::tagAt(QPointF p) const
{
    for (Action a : order)
        if (tags[int(a)].hit.contains(p))
            return a;
    return Action::Count;
}

void Skyline::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    pressed = tagAt(e->position());
    if (pressed == Action::Count)
        return;
    leaveDelay.stop();
    beforeDrag = order;
    pressPos = dragPos = e->position();
}

void Skyline::mouseMoveEvent(QMouseEvent *e)
{
    if (pressed == Action::Count)
    {
        hover(tagAt(e->position()));
        return;
    }
    dragPos = e->position();
    if (!dragging && QLineF(pressPos, dragPos).length() < QApplication::startDragDistance())
        return;
    dragging = true;
    setCursor(Qt::ClosedHandCursor);
    const auto item = std::find(order.begin(), order.end(), pressed);
    const auto dest = order.begin() + qBound(0, qRound((dragPos.x() - target(0)) / spacing), slotsCount - 1);
    if (item < dest)
        std::rotate(item, item + 1, dest + 1);
    if (item > dest)
        std::rotate(dest, item, item + 1);
    animate.start();
    update();
}

void Skyline::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || pressed == Action::Count)
        return;
    const auto action = pressed;
    pressed = Action::Count;
    if (dragging)
    {
        dragging = false;
        if (order != beforeDrag)
            saveOrder();
        unsetCursor();
        hover(Action::Count);
        animate.start();
        update();
    }
    else if (action == tagAt(e->position()))
        choose(action);
}

void Skyline::cancelDrag()
{
    if (dragging)
        order = beforeDrag;
    dragging = false;
    pressed = Action::Count;
    unsetCursor();
}

void Skyline::leaveEvent(QEvent *e)
{
    if (!dragging)
        hover(Action::Count);
    QWidget::leaveEvent(e);
}

void Skyline::choose(Action a)
{
    dismiss();
    // Finish dispatching the mouse release before entering a capture's nested event loop.
    QTimer::singleShot(0, this, [this, a] {
        if (triggered && (!blocked || !blocked()))
            triggered(a);
    });
}

void Skyline::contextMenuEvent(QContextMenuEvent *event)
{
    const auto a = tagAt(event->pos());
    if (a == Action::Count || pressed != Action::Count)
        return;
    menuOpen = true;
    leaveDelay.stop();
    QMenu menu;
    PanelStyle::styleMenu(menu);
    QMenu *replace = nullptr;
    if (a != Action::Panel)
    {
        replace = menu.addMenu("更换挂件");
        PanelStyle::styleMenu(*replace);
        for (int i = 0; i < count; ++i)
            if (std::find(order.begin(), order.end(), Action(i)) == order.end())
            {
                auto *item = replace->addAction(entries[i].label);
                item->setData(i);
            }
        menu.addSeparator();
    }
    auto *open = menu.addAction("打开工具面板");
    auto *reset = menu.addAction("恢复默认排列");
    auto *answer = menu.exec(event->globalPos());
    menuOpen = false;
    if (answer == open)
    {
        choose(Action::Panel);
        return;
    }
    if (answer == reset)
        order = initial;
    else if (answer && replace && replace->actions().contains(answer))
        *std::find(order.begin(), order.end(), a) = Action(answer->data().toInt());
    else
        return;
    saveOrder();
    hovered = Action::Count;
    tags = {};
    for (int i = 0; i < slotsCount; ++i)
        tags[int(order[i])].x = target(i);
    update();
}

bool Skyline::nativeEvent(const QByteArray &type, void *message, qintptr *result)
{
    const auto *msg = static_cast<MSG *>(message);
    if (msg->message == WM_MOUSEACTIVATE)
    {
        *result = MA_NOACTIVATE;
        return true;
    }
    if (msg->message == WM_NCHITTEST)
    {
        POINT pt{short(LOWORD(msg->lParam)), short(HIWORD(msg->lParam))};
        ScreenToClient(msg->hwnd, &pt);
        const QPointF logical(pt.x / devicePixelRatioF(), pt.y / devicePixelRatioF());
        if (tagAt(logical) == Action::Count)
        {
            *result = HTTRANSPARENT;
            return true;
        }
    }
    return QWidget::nativeEvent(type, message, result);
}
