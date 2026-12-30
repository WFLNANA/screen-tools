#include "skyline.h"
#include "ui/panelstyle.h"
#include "ui/actionscene.h"
#include <algorithm>
#include <cmath>
#include <windows.h>
#include <dwmapi.h>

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
                             {"health", "健康助手"}, {"system", "系统信息"}};
static_assert(std::size(entries) == count);

constexpr int edgeHeight = 7;
constexpr char orderKey[] = "skyline/order";
QStringList keys(const Skyline::Order &order)
{
    QStringList result;
    for (auto a : order)
        result.append(entries[int(a)].key);
    return result;
}
} // namespace

QString Skyline::label(Action action)
{
    return action == Action::More ? QString("更多") : QString::fromUtf8(entries[int(action)].label);
}
QImage Skyline::artwork(Action action)
{
    // Share the decoded cells between the live toolbar, quick tools and settings preview.
    static const auto icons = [] {
        const QImage strip(":/themes/skyline-icons.png");
        const int cell = strip.height();
        std::array<QImage, count> images;
        for (int i = 0; i < count; ++i)
            images[i] = strip.copy(i * cell, 0, cell, cell).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        return images;
    }();
    return int(action) >= 0 && int(action) < count ? icons[int(action)] : QImage{};
}

Skyline::Skyline(QSettings &settings) : Skyline(Mode::Desktop, nullptr)
{
    cfg = &settings;
    cfg->beginGroup("skyline");
    auto number = [&](QString key, int value, int low, int high) {
        bool ok = false;
        int n = cfg->value(key, value).toInt(&ok);
        return ok ? qBound(low, n, high) : value;
    };
    opt.enabled = cfg->value("enabled", true).toBool();
    opt.quiet = cfg->value("quiet", true).toBool();
    opt.labels = cfg->value("labels", true).toBool();
    opt.zoom = cfg->value("zoom", true).toBool();
    opt.edge = Edge(number("edge", 0, 0, 2));
    opt.effect = Effect(number("effect", 0, 0, 3));
    opt.wait = number("wait", opt.wait, 0, 1500);
    opt.hideDelay = number("hide", opt.hideDelay, 0, 3000);
    opt.size = number("size", opt.size, Options::minSize, Options::maxSize);
    opt.cardScale = number("cardScale", opt.cardScale, Options::minCardScale, Options::maxCardScale);
    opt.radius = number("radius", opt.radius, 0, 32);
    opt.gap = number("gap", opt.gap, Options::minGap, Options::maxGap);
    opt.textSize = number("textSize", opt.textSize, Options::minTextSize, Options::maxTextSize);
    opt.topDistance = number("topDistance", opt.topDistance, Options::automaticTopDistance, Options::maxTopDistance);
    opt.enter = number("enter", opt.enter, 50, 800);
    opt.exit = number("exit", opt.exit, 50, 800);
    const auto saved = cfg->value("order").toStringList();
    cfg->endGroup();
    Order valid;
    for (const auto &key : saved)
        for (int i = 0; i < count; ++i)
            if (key == entries[i].key && !valid.contains(Action(i)))
                valid.append(Action(i));
    if (!valid.isEmpty())
        opt.order = valid;
    leaveDelay.setInterval(opt.hideDelay);
}
Skyline::Skyline(Mode purpose, QWidget *parent)
    : QWidget(parent, purpose == Mode::Desktop
                          ? Qt::WindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                                            Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
                          : Qt::WindowFlags()),
      mode(purpose)
{
    setObjectName(mode == Mode::Desktop ? "skyline" : mode == Mode::Editor ? "skylinePreview" : "skylineTrial");
    setAccessibleName(mode == Mode::Editor ? "晾衣绳预览，方向键选择挂件，回车调整顺序" : "晾衣绳");
    if (mode == Mode::Desktop)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_QuitOnClose, false);
    }
    if (mode == Mode::Editor)
    {
        setFocusPolicy(Qt::StrongFocus);
        frameTime.start();
        sinceOpen.start();
    }
    setProperty("deskAllowTooltip", true);
    setMouseTracking(true);
    watcher.setInterval(40);
    connect(&watcher, &QTimer::timeout, this, &Skyline::poll);
    leaveDelay.setSingleShot(true);
    connect(&leaveDelay, &QTimer::timeout, this, &Skyline::retract);
    animate.setInterval(16);
    animate.setTimerType(Qt::PreciseTimer);
    connect(&animate, &QTimer::timeout, this, &Skyline::advance);
    connect(&slide, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&slide, &QVariantAnimation::finished, this, [this] {
        if (slide.endValue().toReal() != 0)
            return;
        if (replaying)
        {
            replaying = false;
            reveal(nullptr);
        }
        else
            dismiss();
    });
    if (mode == Mode::Desktop)
        connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *s) {
            if (!current || current == s)
                dismiss();
        });
}

void Skyline::configure(const Options &value)
{
    if (mode != Mode::Editor)
        dismiss();
    else
    {
        cancelDrag();
        slide.stop();
        animate.stop();
        replaying = false;
    }
    opt = value;
    leaveDelay.setInterval(opt.hideDelay);
    if (cfg)
    {
        cfg->beginGroup("skyline");
        cfg->setValue("enabled", opt.enabled);
        cfg->setValue("quiet", opt.quiet);
        cfg->setValue("zoom", opt.zoom);
        cfg->setValue("labels", opt.labels);
        cfg->setValue("edge", int(opt.edge));
        cfg->setValue("effect", int(opt.effect));
        cfg->setValue("wait", opt.wait);
        cfg->setValue("hide", opt.hideDelay);
        cfg->setValue("size", opt.size);
        cfg->setValue("cardScale", opt.cardScale);
        cfg->setValue("gap", opt.gap);
        cfg->setValue("textSize", opt.textSize);
        cfg->setValue("topDistance", opt.topDistance);
        cfg->setValue("radius", opt.radius);
        cfg->setValue("enter", opt.enter);
        cfg->setValue("exit", opt.exit);
        cfg->setValue("order", keys(opt.order));
        cfg->endGroup();
        setRunning(opt.enabled);
    }
    if (mode == Mode::Editor)
    {
        selected = qBound(0, selected, int(opt.order.size() - 1));
        hovered = Action::Count;
        layoutTags(size());
        update();
    }
}
void Skyline::replay()
{
    if (mode != Mode::Editor || !motion)
        return;
    replaying = true;
    retract();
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
    if (cfg)
        cfg->setValue(orderKey, keys(opt.order));
    if (reordered)
        reordered(opt.order);
}
void Skyline::dismiss()
{
    cancelDrag();
    pending.clear();
    leaveDelay.stop();
    animate.stop();
    slide.stop();
    hovered = Action::Count;
    armed = false;
    hide();
    current.clear();
}

// Compare native frame and monitor rectangles in physical pixels. A normal
// maximized window still has a caption, even with an auto-hidden taskbar.
bool Skyline::fullscreenOn(const QScreen &screen)
{
    const auto origin = screen.geometry().topLeft();
    const auto monitor = MonitorFromPoint({origin.x(), origin.y()}, MONITOR_DEFAULTTONULL);
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info))
        return false;
    struct Check
    {
        RECT rect;
        bool full = false;
    } check{info.rcMonitor};
    EnumWindows(
        [](HWND hwnd, LPARAM data) -> BOOL {
            auto &c = *reinterpret_cast<Check *>(data);
            if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || hwnd == GetShellWindow() || hwnd == GetDesktopWindow())
                return TRUE;
            const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
            const auto ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT)) ||
                ((style & WS_CAPTION) == WS_CAPTION && IsZoomed(hwnd)))
                return TRUE;
            RECT bounds{};
            if (!GetWindowRect(hwnd, &bounds))
                return TRUE;
            const auto covers = [&](RECT r) {
                return r.left <= c.rect.left + 1 && r.top <= c.rect.top + 1 && r.right >= c.rect.right - 1 &&
                       r.bottom >= c.rect.bottom - 1;
            };
            if (!covers(bounds))
                return TRUE;
            wchar_t name[64]{};
            GetClassNameW(hwnd, name, 64);
            if (!wcscmp(name, L"WorkerW") || !wcscmp(name, L"Progman") || !wcscmp(name, L"Shell_TrayWnd"))
                return TRUE;
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
                return TRUE;
            RECT frame{};
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) &&
                !covers(frame))
                return TRUE;
            c.full = true;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&check));
    return check.full;
}

qreal Skyline::distance(QPointF p, QSize bounds) const
{
    if (!vertical())
        return p.y();
    return opt.edge == Edge::Left ? p.x() : bounds.width() - 1 - p.x();
}
QPointF Skyline::point(qreal along, qreal across) const
{
    if (!vertical())
        return {along, across};
    return {opt.edge == Edge::Left ? across : width() - across, along};
}

void Skyline::poll()
{
    if (menuOpen)
        return;
    const auto pos = pointerPosition();
    auto *s = QGuiApplication::screenAt(pos);
    const bool trial = mode == Mode::Trial;
    const auto bounds = trial ? QRect(parentWidget()->mapToGlobal(QPoint(0, 0)), parentWidget()->size())
                        : s   ? s->geometry()
                              : QRect();
    const auto d = distance(pos - bounds.topLeft(), bounds.size());
    const bool edge = bounds.contains(pos) && d >= 0 && d < edgeHeight;
    // Outside the trigger strip a hidden launcher needs no keyboard,
    // recording, popup or foreground-window checks. Back off away from the edge.
    const bool resting = !isVisible() && !edge;
    const int interval = resting && d > 96 ? 85 : 40;
    if (watcher.interval() != interval)
        watcher.setInterval(interval);
    if (resting)
    {
        armed = true;
        pending.clear();
        return;
    }
    const bool down = (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000;
    if (!edge || pending != s || down)
        pending.clear();
    if (!edge)
        armed = true;
    // Only inspect other windows on edge entry, just before reveal and periodically
    // while visible. Normal mouse movement never needs a window enumeration.
    const bool checkFull = opt.quiet && !trial &&
                           ((isVisible() && (s != current || !screenCheck.isValid() || screenCheck.hasExpired(150))) ||
                            (!isVisible() && edge && !down && armed && (!pending || dwell.elapsed() >= opt.wait)));
    if (checkFull)
        screenCheck.start();
    if (!s || !bounds.contains(pos) || (blocked && blocked()) || QApplication::activePopupWidget() ||
        (!trial && QApplication::activeModalWidget()) || (checkFull && fullscreenOn(*s)))
    {
        if (isVisible() || edge || pending)
            dismiss();
        return;
    }
    if (isVisible() && (GetAsyncKeyState(VK_ESCAPE) & 0x8000))
    {
        dismiss();
        return;
    }
    if (pressed != Action::Count)
    {
        if (!down && QWidget::mouseGrabber() != this)
            cancelDrag();
        return;
    }
    if (isVisible() && (s != current || length() != (vertical() ? bounds.height() : bounds.width()) ||
                        (!trial && (opt.edge == Edge::Right ? geometry().topRight() != bounds.topRight()
                                                            : geometry().topLeft() != bounds.topLeft()))))
    {
        dismiss();
        armed = true;
    }
    if (!isVisible())
    {
        if (edge && down)
            armed = false;
        if (!edge || !armed)
            return;
        if (!pending)
        {
            pending = s;
            dwell.start();
        }
        if (dwell.elapsed() >= opt.wait)
        {
            pending.clear();
            reveal(s);
        }
        return;
    }
    if (down && tagAt(mapFromGlobal(pos)) == Action::Count)
    {
        dismiss();
        return;
    }
    qreal keepOpenDepth = extent;
    if (!vertical() && opt.topDistance != Options::automaticTopDistance)
    {
        // A deep curve should not hold the bar open across empty space near its ends.
        const qreal x = pos.x() - bounds.left();
        const qreal center = length() * .5;
        const qreal nearest = center + std::copysign(qMax(0., std::abs(x - center) - unit * .6), x - center);
        keepOpenDepth = extent - depth + cord(nearest);
    }
    if (d < keepOpenDepth)
    {
        leaveDelay.stop();
        if (slide.endValue().toReal() == 0)
            reveal(s);
    }
    else if (!leaveDelay.isActive() && slide.endValue().toReal() != 0)
        leaveDelay.start();
}

void Skyline::layoutTags(QSize bounds)
{
    const bool editor = mode == Mode::Editor;
    const qreal len = vertical() ? bounds.height() : bounds.width();
    const qreal cross = vertical() ? bounds.width() : bounds.height();
    const int n = int(opt.order.size());
    qreal base = opt.size + (opt.labels ? 47 : 24);
    if (opt.labels)
    {
        QFont labelFont = font();
        labelFont.setPixelSize(opt.textSize);
        labelFont.setWeight(QFont::DemiBold);
        const QFontMetricsF metrics(labelFont);
        base = qMax(base, opt.size + metrics.height() + 24);
        for (auto action : opt.order)
            base = qMax(base, metrics.horizontalAdvance(label(action)) + 16);
    }
    base *= opt.cardScale / 100.;
    const qreal largestPendant = base * (vertical() && opt.labels ? 1.17 : 1.09);
    const qreal pitch = largestPendant + opt.gap;
    const qreal available = qMax(1., len - 8);
    shown = opt.order;
    const bool limitTop = !vertical() && opt.topDistance != Options::automaticTopDistance;
    if (editor)
    {
        const qreal crossRoom = cross - (vertical() ? 0 : 24);
        const qreal previewDepth = limitTop ? opt.topDistance : 59.;
        scale =
            qMax(.01, std::min({.74, available / ((n + .72) * pitch), crossRoom / (base * 1.35 + 40 + previewDepth)}));
        spacing = pitch * scale;
    }
    else
    {
        const int capacity = qMax(2, int(available / 52));
        if (n > capacity)
        {
            shown = opt.order.mid(0, capacity - 1);
            shown.append(Action::More);
        }
        spacing = qMin(pitch, available / (shown.size() + .45));
        scale = qMin(1., spacing / largestPendant);
        scale = qMax(qMin(1., 44. / base), scale);
    }
    unit = base * scale;
    span = qMin(len * .99, spacing * (shown.size() + 1.05));
    depth = qMin(editor ? 59 * scale : qBound(37., len * .042, 68.), span * .125);
    const qreal pendantExtent = unit * 1.35 + 26 * scale;
    if (limitTop)
    {
        const qreal room = qMax(0., cross - pendantExtent - (editor ? 24 : 20));
        depth = qMin(opt.topDistance * (editor ? scale : 1.), room);
    }
    extent = depth + pendantExtent;
    motion = PanelStyle::motionEnabled() && opt.effect != Effect::None;
    tags = {};
    const int total = int(shown.size());
    for (int i = 0; i < total; ++i)
        tags[int(shown[i])].x = len * .5 + (i - (total - 1) * .5) * spacing;
}
void Skyline::resizeEvent(QResizeEvent *)
{
    if (mode == Mode::Editor)
        layoutTags(size());
}
void Skyline::reveal(QScreen *s)
{
    const bool editor = mode == Mode::Editor;
    const bool continuing = !editor && isVisible() && current == s;
    const qreal from = continuing ? slide.currentValue().toReal() : 0.;
    leaveDelay.stop();
    current = s;
    if (!continuing && !editor)
    {
        const auto bounds = mode == Mode::Trial ? parentWidget()->rect() : s->geometry();
        layoutTags(bounds.size());
        const int thick = qCeil(extent + 20);
        QRect area = bounds;
        if (!vertical())
            area.setHeight(thick);
        else if (opt.edge == Edge::Left)
            area.setWidth(thick);
        else
            area.setLeft(bounds.right() - thick + 1);
        if (mode == Mode::Desktop)
            setScreen(s);
        setGeometry(area);
    }
    frameTime.start();
    sinceOpen.start();
    slide.stop();
    slide.setStartValue(from);
    slide.setEndValue(1.);
    slide.setDuration(motion ? opt.enter : 0);
    slide.setEasingCurve(opt.effect == Effect::Swing ? QEasingCurve::OutBack : QEasingCurve::OutCubic);
    slide.start();
    if (motion)
        animate.start();
    if (!editor)
    {
        show();
        if (mode == Mode::Trial)
            raise();
    }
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
    const qreal from =
        mode == Mode::Editor && slide.state() != QAbstractAnimation::Running ? 1. : slide.currentValue().toReal();
    slide.stop();
    slide.setStartValue(from);
    slide.setEndValue(0.);
    slide.setDuration(opt.exit);
    slide.setEasingCurve(QEasingCurve::InCubic);
    slide.start();
}

qreal Skyline::target(int i) const
{
    return length() * .5 + (i - (shown.size() - 1) * .5) * spacing;
}

void Skyline::advance()
{
    const auto fraction = motion ? 1 - std::pow(.72, std::clamp<qint64>(frameTime.restart(), 6, 40) / 16.67) : 1.;
    bool moving = motion && opt.effect == Effect::Swing && sinceOpen.elapsed() < 600;
    for (int i = 0; i < shown.size(); ++i)
    {
        auto &tag = tags[int(shown[i])];
        const auto delta = target(i) - tag.x;
        const auto lift = (opt.zoom && motion && hovered == shown[i] ? 1. : 0.) - tag.hover;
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
    setToolTip(a == Action::Count ? QString() : label(a));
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
    const qreal t = (x - length() * .5) * 2 / span;
    qreal y = depth - (depth + 3) * t * t;
    for (const auto &tag : tags)
        if (tag.hover > .002)
        {
            const auto diff = (x - tag.x) / (.83 * spacing);
            y += tag.hover * 7 * scale * std::exp(-diff * diff);
        }
    if (!vertical() && opt.topDistance != Options::automaticTopDistance)
        return qBound(0., y, depth);
    return y;
}

void Skyline::paintEvent(QPaintEvent *)
{
    if (!span)
        return;
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    const bool editor = mode == Mode::Editor;
    if (editor)
    {
        QPainterPath clip;
        clip.addRoundedRect(rect(), 14, 14);
        p.setClipPath(clip);
        const auto bg = PanelStyle::landscape(PanelStyle::darkTheme(), QSizeF(size()) * devicePixelRatioF());
        QSizeF fit = bg.size();
        fit.scale(size(), Qt::KeepAspectRatioByExpanding);
        p.drawPixmap(QRectF((width() - fit.width()) * (opt.edge == Edge::Left    ? .2
                                                       : opt.edge == Edge::Right ? .78
                                                                                 : .5),
                            (height() - fit.height()) * .45, fit.width(), fit.height()),
                     bg, bg.rect());
        if (!vertical())
        {
            p.setPen(Qt::white);
            p.drawText(rect().adjusted(14, 0, -14, -9), Qt::AlignBottom | Qt::AlignLeft,
                       opt.enabled ? "实时预览" : "已暂停触发");
            p.drawText(rect().adjusted(14, 0, -14, -9), Qt::AlignBottom | Qt::AlignRight, "拖动挂件排序");
        }
    }
    const qreal progress = editor && slide.state() != QAbstractAnimation::Running ? 1. : slide.currentValue().toReal();
    if (opt.effect == Effect::Fade)
        p.setOpacity(progress);
    else
    {
        const qreal travel =
            (!vertical() && opt.topDistance != Options::automaticTopDistance) ? qMin(1., progress) : progress;
        p.translate(point(0, (travel - 1) * (extent + 16)) - point(0, 0));
    }
    QPainterPath path;
    for (int i = 0; i <= 96; ++i)
    {
        const auto x = length() * .5 + span * (i / 96. - .5);
        if (i == 0)
            path.moveTo(point(x, cord(x)));
        else
            path.lineTo(point(x, cord(x)));
    }
    p.setPen(QPen(QColor(13, 55, 116, 51), 2.35));
    p.drawPath(path.translated(0, 1.6));
    p.setPen(QPen(QColor("#2e4562"), 1.7));
    p.drawPath(path);
    p.setPen(QPen(QColor(255, 255, 255, 112), .6));
    p.drawPath(path.translated(0, -.79));
    for (int i = 0; i < shown.size(); ++i)
        if (shown[i] != pressed)
            paintTag(p, shown[i], i);
    if (pressed != Action::Count)
        paintTag(p, pressed, int(std::find(shown.begin(), shown.end(), pressed) - shown.begin()));
}

void Skyline::paintTag(QPainter &p, Action a, int slot)
{
    constexpr double tilt[] = {-3.5, 2, -2.5, 1.5, 0, -1.7, 2.8, -2, 3.4};
    auto &tag = tags[int(a)];
    const bool hero = a == Action::Panel;
    const bool moving = dragging && a == pressed;
    const qreal w = unit * (hero ? 1.08 : 1.) * (vertical() && opt.labels ? 1.18 : 1.);
    const qreal h = unit * (hero ? 1.1 : 1.) * (opt.labels ? 1.055 : 1.);
    const qreal contentScale = scale * opt.cardScale / 100.;
    const qreal radius = qMin(opt.radius * contentScale, qMin(w, h) * .5);
    const qreal offset = 10 * contentScale;
    const qreal dir = opt.edge == Edge::Right ? -1. : 1.;
    const QRectF face =
        vertical() ? QRectF(dir > 0 ? offset : -offset - w, -h / 2, w, h) : QRectF(-w / 2, offset, w, h);
    const auto t = sinceOpen.isValid() ? sinceOpen.elapsed() : 600;
    const bool swinging = motion && opt.effect == Effect::Swing;
    const auto swing = swinging && t < 600 ? std::sin(t / 79.) * std::exp(-t / 195.) * (slot % 2 ? 4 : -4) : 0;
    const auto angle = swinging ? tilt[slot % std::size(tilt)] * (1 - tag.hover) + swing : 0;
    const auto zoom = moving && motion ? 1.08 : 1 + tag.hover * .108;
    p.save();
    p.translate(moving ? dragPos - face.center() : point(tag.x, cord(tag.x)));
    p.rotate(moving ? 0 : angle);
    p.scale(zoom, zoom);
    tag.hit = p.worldTransform().mapRect(face.adjusted(-2, -2, 2, 2));
    // Feather the shadow in logical pixels so that it follows each individual swing.
    p.setPen(Qt::NoPen);
    for (int i = 14; i > 0; --i)
    {
        const auto d = i * .75 * scale;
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
        const auto &t = PanelStyle::tokens();
        fill.setColorAt(0, t.base);
        fill.setColorAt(1, t.alternateBase);
    }
    p.setBrush(fill);
    p.setPen(QPen(QColor(255, 255, 255, hero ? 130 : 210), .85));
    p.drawRoundedRect(face, radius, radius);

    if (mode == Mode::Editor && hasFocus() && selected == slot)
    {
        p.setPen(QPen(QColor("#ffbb35"), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(face.adjusted(-2, -2, 2, 2), radius + 2, radius + 2);
    }
    const qreal size = opt.size * contentScale;
    QFont labelFont = font();
    labelFont.setPixelSize(qMax(1, qRound(opt.textSize * contentScale)));
    labelFont.setWeight(hero ? QFont::DemiBold : QFont::Medium);
    const qreal labelHeight = opt.labels ? QFontMetricsF(labelFont).height() : 0.;
    const qreal labelGap = opt.labels ? 3 * contentScale : 0.;
    const qreal iconY = face.center().y() - (size + labelHeight + labelGap) / 2 + (vertical() ? 0 : contentScale * 3);
    const QRectF iconBox(face.center().x() - size / 2, iconY, size, size);
    if (a == Action::More)
    {
        p.setBrush(QColor("#225edf"));
        p.setPen(Qt::NoPen);
        for (int i = -1; i <= 1; ++i)
            p.drawEllipse(iconBox.center() + QPointF(i * size * .34, 0), size * .105, size * .105);
    }
    else
        p.drawImage(iconBox, artwork(a));
    if (opt.labels)
    {
        p.setFont(labelFont);
        p.setPen(hero ? QColor(Qt::white) : PanelStyle::tokens().text);
        p.drawText(QRectF(face.left(), iconBox.bottom() + labelGap, w, labelHeight), Qt::AlignCenter, label(a));
    }
    if (vertical())
        p.rotate(-90 * dir);
    p.scale(contentScale, contentScale * (opt.labels ? 1. : .76));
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
    for (Action a : shown)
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
    selected = int(shown.indexOf(pressed));
    leaveDelay.stop();
    beforeDrag = shown;
    pressPos = dragPos = e->position();
    update();
}
void Skyline::mouseMoveEvent(QMouseEvent *e)
{
    if (pressed == Action::Count)
    {
        hover(tagAt(e->position()));
        return;
    }
    if (pressed == Action::More || mode == Mode::Trial)
        return;
    dragPos = e->position();
    if (!dragging && QLineF(pressPos, dragPos).length() < QApplication::startDragDistance())
        return;
    dragging = true;
    setCursor(Qt::ClosedHandCursor);
    const int last = int(shown.size()) - 1 - (shown.last() == Action::More ? 1 : 0);
    selected = qBound(0, qRound((axis(dragPos) - target(0)) / spacing), last);
    shown.move(shown.indexOf(pressed), selected);
    if (motion)
        animate.start();
    else
        advance();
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
        if (shown != beforeDrag)
        {
            for (int i = 0; i < shown.size(); ++i)
                if (shown[i] != Action::More)
                    opt.order[i] = shown[i];
            saveOrder();
        }
        unsetCursor();
        hover(Action::Count);
        if (motion)
            animate.start();
        update();
    }
    else if (action == tagAt(e->position()))
    {
        if (mode == Mode::Editor)
            editMenu(action, e->globalPosition().toPoint());
        else if (action == Action::More)
            moreMenu(e->globalPosition().toPoint());
        else
            choose(action);
    }
}
void Skyline::cancelDrag()
{
    if (dragging)
        shown = beforeDrag;
    dragging = false;
    pressed = Action::Count;
    unsetCursor();
}
void Skyline::keyPressEvent(QKeyEvent *e)
{
    if (mode == Mode::Editor && !shown.isEmpty())
    {
        const int k = e->key();
        if (k == Qt::Key_Enter || k == Qt::Key_Return || k == Qt::Key_Space || k == Qt::Key_Menu)
        {
            const auto a = shown[selected];
            editMenu(a, mapToGlobal(tags[int(a)].hit.center().toPoint()));
            return;
        }
        if (k == Qt::Key_Up || k == Qt::Key_Left || k == Qt::Key_Down || k == Qt::Key_Right)
        {
            selected = qBound(0, selected + ((k == Qt::Key_Up || k == Qt::Key_Left) ? -1 : 1), int(shown.size() - 1));
            setAccessibleDescription(label(shown[selected]));
            update();
            return;
        }
    }
    QWidget::keyPressEvent(e);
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
    QTimer::singleShot(0, this, [this, a] {
        if (triggered && (!blocked || !blocked()))
            triggered(a);
    });
}
void Skyline::moreMenu(QPoint global)
{
    QMenu menu(this);
    PanelStyle::styleMenu(menu);
    for (int i = int(shown.size()) - 1; i < opt.order.size(); ++i)
        menu.addAction(label(opt.order[i]))->setData(int(opt.order[i]));
    menuOpen = true;
    leaveDelay.stop();
    auto *picked = menu.exec(global);
    menuOpen = false;
    if (picked)
        choose(Action(picked->data().toInt()));
}
void Skyline::contextMenuEvent(QContextMenuEvent *event)
{
    if (mode == Mode::Trial || pressed != Action::Count)
        return;
    const auto a = tagAt(event->pos());
    if (a != Action::Count)
        editMenu(a, event->globalPos());
}
void Skyline::editMenu(Action a, QPoint global)
{
    menuOpen = true;
    leaveDelay.stop();
    const bool desktop = mode == Mode::Desktop;
    const int index = int(opt.order.indexOf(a));
    QMenu menu(this);
    PanelStyle::styleMenu(menu);
    QMenu *replace = nullptr;
    if (desktop && index >= 0 && opt.order.size() < count)
    {
        replace = menu.addMenu("更换挂件");
        PanelStyle::styleMenu(*replace);
        for (int i = 0; i < count; ++i)
            if (!opt.order.contains(Action(i)))
                replace->addAction(label(Action(i)))->setData(i);
        menu.addSeparator();
    }
    QAction *prev = nullptr, *next = nullptr, *remove = nullptr;
    if (index >= 0)
    {
        prev = menu.addAction(vertical() ? "向上移" : "向左移");
        next = menu.addAction(vertical() ? "向下移" : "向右移");
        remove = menu.addAction("从晾衣绳移除");
        prev->setEnabled(index > 0);
        next->setEnabled(index + 1 < opt.order.size());
        remove->setEnabled(opt.order.size() > 1);
        menu.addSeparator();
    }
    auto *open = desktop ? menu.addAction("打开工具面板") : nullptr;
    auto *settings = desktop ? menu.addAction("晾衣绳设置") : nullptr;
    auto *reset = menu.addAction("恢复默认排列");
    auto *answer = menu.exec(global);
    menuOpen = false;
    if (!answer)
        return;
    if (answer == open)
    {
        choose(Action::Panel);
        return;
    }
    if (answer == settings)
    {
        dismiss();
        if (openSettings)
            openSettings();
        return;
    }
    if (answer == reset)
        opt.order = Options{}.order;
    else if (answer == remove)
        opt.order.removeAt(index);
    else if (answer == prev || answer == next)
    {
        selected = index + (answer == prev ? -1 : 1);
        opt.order.move(index, selected);
    }
    else if (replace && replace->actions().contains(answer))
        opt.order[index] = Action(answer->data().toInt());
    else
        return;
    selected = qMin(selected, int(opt.order.size()) - 1);
    hovered = Action::Count;
    layoutTags(mode == Mode::Desktop && current ? current->geometry().size() : size());
    saveOrder();
    update();
}
bool Skyline::nativeEvent(const QByteArray &type, void *message, qintptr *result)
{
    if (mode != Mode::Desktop)
        return QWidget::nativeEvent(type, message, result);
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
