#include "recordhud.h"
#include <dwmapi.h>
#include <windows.h>

namespace
{
enum class HudIcon
{
    Sound,
    Mic,
    Pause,
    Continue,
    Stop
};
QIcon hudIcon(HudIcon icon, bool active = true)
{
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);
    QColor ink(icon == HudIcon::Stop ? "#ff6975" : active ? "#eef1f8" : "#9499a9");
    p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (icon == HudIcon::Sound)
    {
        p.drawPolygon(QPolygonF{{3, 10}, {7, 10}, {12, 6}, {12, 18}, {7, 14}, {3, 14}});
        if (active)
        {
            p.drawArc(QRectF(9, 7, 9, 10), -55 * 16, 110 * 16);
            p.drawArc(QRectF(7, 4, 15, 16), -48 * 16, 96 * 16);
        }
    }
    else if (icon == HudIcon::Mic)
    {
        p.drawRoundedRect(QRectF(9, 3.5, 6, 11.5), 3, 3);
        p.drawArc(QRectF(5.5, 6, 13, 12), 180 * 16, 180 * 16);
        p.drawLine(QPointF(12, 18), QPointF(12, 21));
        p.drawLine(QPointF(9, 21), QPointF(15, 21));
    }
    else
    {
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        if (icon == HudIcon::Pause)
        {
            p.drawRoundedRect(QRectF(6, 5, 4, 14), 1, 1);
            p.drawRoundedRect(QRectF(14, 5, 4, 14), 1, 1);
        }
        else if (icon == HudIcon::Continue)
            p.drawPolygon(QPolygonF{{7, 4}, {19, 12}, {7, 20}});
        else
            p.drawRoundedRect(QRectF(5.5, 5.5, 13, 13), 2, 2);
    }
    if (!active && (icon == HudIcon::Mic || icon == HudIcon::Sound))
        p.drawLine(QPointF(3, 3), QPointF(20, 20));
    pm.setDevicePixelRatio(2);
    return QIcon(pm);
}
bool excludeFromCapture(HWND window)
{
    const auto os = QOperatingSystemVersion::current();
    DWORD affinity = 0;
    constexpr DWORD exclude = 0x11;
    return os.microVersion() >= 19041 && SetWindowDisplayAffinity(window, exclude) &&
           GetWindowDisplayAffinity(window, &affinity) && affinity == exclude;
}
QRect asRectangle(RECT r)
{
    return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
}
BOOL CALLBACK listWorkAreas(HMONITOR monitor, HDC, LPRECT, LPARAM data)
{
    MONITORINFO info{sizeof(info)};
    if (GetMonitorInfoW(monitor, &info))
        reinterpret_cast<QList<QRect> *>(data)->append(asRectangle(info.rcWork));
    return TRUE;
}
std::optional<QPoint> outsidePosition(const QRect &area, const QRect &bar)
{
    QList<QRect> monitors;
    EnumDisplayMonitors(nullptr, nullptr, listWorkAreas, reinterpret_cast<LPARAM>(&monitors));
    std::optional<QPoint> result;
    qint64 score = std::numeric_limits<qint64>::max();
    for (QRect screen : monitors)
    {
        QRect left = screen, right = screen, top = screen, bottom = screen;
        left.setRight(qMin(screen.right(), area.left() - 1));
        right.setLeft(qMax(screen.left(), area.right() + 1));
        top.setBottom(qMin(screen.bottom(), area.top() - 1));
        bottom.setTop(qMax(screen.top(), area.bottom() + 1));
        for (QRect zone : {left, right, top, bottom})
        {
            if (zone.width() < bar.width() || zone.height() < bar.height())
                continue;
            QPoint pos(qBound(zone.left(), bar.x(), zone.right() - bar.width() + 1),
                       qBound(zone.top(), bar.y(), zone.bottom() - bar.height() + 1));
            QPoint delta = bar.topLeft() - pos;
            qint64 distance = qint64(delta.x()) * delta.x() + qint64(delta.y()) * delta.y();
            if (distance < score)
            {
                result = pos;
                score = distance;
            }
        }
    }
    return result;
}
} // namespace

RecordHud::RecordHud() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
    pointerBadge(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                              Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus)
{
    pointerBadge.setObjectName("recordPointerBadge");
    pointerBadge.setAttribute(Qt::WA_ShowWithoutActivating);
    pointerBadge.setFixedSize(14, 14);
    pointerBadge.setAlignment(Qt::AlignCenter);
    pointerBadge.setMask(QRegion(pointerBadge.rect(), QRegion::Ellipse));
    followPointer.setInterval(16);
    connect(&followPointer, &QTimer::timeout, this, &RecordHud::positionPointerBadge);
    setAttribute(Qt::WA_TranslucentBackground);
    auto colors = palette();
    colors.setColor(QPalette::Window, QColor("#202536"));
    setPalette(colors);
    setWindowTitle("录屏控制条");
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *surface = new QFrame(this);
    surface->setObjectName("recordingSurface");
    outer->addWidget(surface);
    auto *row = new QHBoxLayout(surface);
    row->setContentsMargins(13, 7, 8, 7);
    row->setSpacing(5);
    // The left grip and clock remain draggable even when buttons fill the rest of the bar.
    auto *grip = new QLabel("⠿");
    grip->setStyleSheet("color:#9ba1b0;font-size:17px");
    grip->setCursor(Qt::SizeAllCursor);
    row->addWidget(grip);
    dot = new QLabel;
    dot->setFixedSize(8, 8);
    row->addWidget(dot);
    mode = new QLabel("录屏");
    time = new QLabel("00:00");
    time->setStyleSheet("color:#c6d5ff;font-family:Consolas;font-size:15px;font-weight:600");
    row->addWidget(mode);
    row->addWidget(time);
    auto button = [&](QString label, auto callback) {
        auto *b = new QPushButton(label);
        b->setCursor(Qt::PointingHandCursor);
        b->setAccessibleName(label);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, callback);
        return b;
    };
    auto changeSources = [this] {
        speaker->setIcon(hudIcon(HudIcon::Sound, speaker->isChecked()));
        mic->setIcon(hudIcon(HudIcon::Mic, mic->isChecked()));
        if (stage == Stage::Recording && sourcesChanged)
            sourcesChanged(speaker->isChecked(), mic->isChecked());
    };
    speaker = button("系统声音", changeSources);
    mic = button("麦克风", changeSources);
    speaker->setCheckable(true);
    mic->setCheckable(true);
    start = button("开始录制", [this] { beginCountdown(); });
    start->setObjectName("startRecording");
    cancel = button("取消", [this] { cancelPreparation(); });
    pause = button("暂停", [this] {
        if (togglePause)
            togglePause();
    });
    stop = button("停止保存", [this] {
        if (stopRequested)
            stopRequested();
    });
    stop->setObjectName("stopRecording");
    stop->setIcon(hudIcon(HudIcon::Stop));
    pause->setIcon(hudIcon(HudIcon::Pause));
    setStyleSheet("QFrame#recordingSurface{background:#202536;border:1px solid #4b536b;border-radius:12px}"
                  "QLabel{color:#fff;background:transparent;font-size:13px}"
                  "QPushButton{background:transparent;color:#e5e7ed;border:0;border-radius:7px;padding:7px 10px}"
                  "QPushButton:focus{border:1px solid #a5bafa} "
                  "QPushButton:checked{color:#dce6ff;background:#38476f}"
                  "QPushButton#startRecording{background:#385ecb;color:white}"
                  "QPushButton#stopRecording{background:#493242;color:#ffc1c5} QPushButton:disabled{color:#9da2af}");
    countdown.setInterval(1000);
    countdown.setTimerType(Qt::PreciseTimer);
    connect(&countdown, &QTimer::timeout, this, [this] {
        if (--secondsLeft > 0)
        {
            time->setNum(secondsLeft);
            return;
        }
        countdown.stop();
        stage = Stage::Recording;
        if (!badgeExcluded)
        {
            followPointer.stop();
            pointerBadge.hide();
        }
        showControls(false);
        mode->setText("准备中");
        displayTime();
        pause->setEnabled(false);
        stop->setEnabled(true);
        exclusionVerified = excludeFromCapture(reinterpret_cast<HWND>(winId()));
        if (!exclusionVerified)
        {
            auto h = reinterpret_cast<HWND>(winId());
            RECT current{};
            hide();
            if (GetWindowRect(h, &current))
                if (auto pos = outsidePosition(recordedArea, asRectangle(current)))
                {
                    SetWindowPos(h, HWND_TOPMOST, pos->x(), pos->y(), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                    if (GetWindowRect(h, &current) && !recordedArea.intersects(asRectangle(current)))
                        show();
                }
        }
        DwmFlush();
        auto run = std::move(begin);
        if (run)
            run(speaker->isChecked(), mic->isChecked());
    });
    refresh.setInterval(200);
    connect(&refresh, &QTimer::timeout, this, &RecordHud::displayTime);
}
void RecordHud::showControls(bool preparation)
{
    for (auto *b : {start, cancel})
        b->setVisible(preparation);
    for (auto *b : {speaker, mic})
    {
        b->show();
        b->setEnabled(preparation || b->isChecked());
    }
    pause->setVisible(!preparation);
    stop->setVisible(!preparation);
    time->setVisible(!preparation);
    adjustSize();
}
void RecordHud::prepare(const QRect &region, bool sys, bool microphone, std::function<void(bool, bool)> callback,
                        std::function<void()> onCancel, QSize outputSize)
{
    if (stage != Stage::Idle)
        return;
    stage = Stage::Prepare;
    pointerBadge.setText({});
    pointerBadge.setStyleSheet("background:#ce8c17;border:2px solid white;border-radius:7px");
    badgeExcluded = excludeFromCapture(reinterpret_cast<HWND>(pointerBadge.winId()));
    positionPointerBadge();
    followPointer.start();
    recordedArea = region;
    begin = std::move(callback);
    cancelled = std::move(onCancel);
    speaker->setChecked(sys);
    mic->setChecked(microphone);
    mode->setText(outputSize.isEmpty() ? QStringLiteral("录屏 · MP4") :
                  QStringLiteral("MP4 · %1 × %2").arg(outputSize.width()).arg(outputSize.height()));
    dot->setStyleSheet("background:#ff646e;border-radius:4px");
    showControls(true);
    speaker->setIcon(hudIcon(HudIcon::Sound, sys));
    mic->setIcon(hudIcon(HudIcon::Mic, microphone));
    positionBorder(region);
    show();
    HWND handle = reinterpret_cast<HWND>(winId());
    exclusionVerified = excludeFromCapture(handle);
    RECT target{region.left(), region.top(), region.right() + 1, region.bottom() + 1}, bar;
    MONITORINFO m{sizeof(m)};
    if (GetMonitorInfoW(MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST), &m) && GetWindowRect(handle, &bar))
    {
        const int w = bar.right - bar.left, h = bar.bottom - bar.top;
        const int x =
            qBound(int(m.rcWork.left), region.center().x() - w / 2, qMax(int(m.rcWork.left), int(m.rcWork.right) - w));
        const int y =
            qBound(int(m.rcWork.top), region.bottom() + 10, qMax(int(m.rcWork.top), int(m.rcWork.bottom) - h - 12));
        SetWindowPos(handle, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        if (!exclusionVerified && !outsidePosition(region, QRect(x, y, w, h)))
        {
            mode->setText(mode->text() + "\n录制时隐藏控制条 · 从托盘停止");
            adjustSize();
        }
    }
    raise();
    activateWindow();
    start->setFocus();
}
void RecordHud::positionBorder(const QRect &area)
{
    // All four strips sit wholly outside the captured physical rectangle, even on displays with negative origins.
    constexpr int line = 2;
    const std::array<QRect, 4> strips{QRect(area.left() - line, area.top() - line, area.width() + 2 * line, line),
                                      QRect(area.left() - line, area.bottom() + 1, area.width() + 2 * line, line),
                                      QRect(area.left() - line, area.top(), line, area.height()),
                                      QRect(area.right() + 1, area.top(), line, area.height())};
    for (size_t i = 0; i < edges.size(); ++i)
    {
        auto &edge = edges[i];
        if (!edge)
        {
            edge = std::make_unique<QWidget>(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                                                          Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
            edge->setAttribute(Qt::WA_ShowWithoutActivating);
            edge->setStyleSheet("background:#00be63");
        }
        const auto &r = strips[i];
        RECT box{r.x(), r.y(), r.right() + 1, r.bottom() + 1};
        if (!MonitorFromRect(&box, MONITOR_DEFAULTTONULL))
        {
            edge->hide();
            continue;
        }
        HWND h = reinterpret_cast<HWND>(edge->winId());
        edge->show();
        SetWindowPos(h, HWND_TOPMOST, r.x(), r.y(), r.width(), r.height(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        excludeFromCapture(h);
    }
}
void RecordHud::beginCountdown()
{
    if (stage != Stage::Prepare)
        return;
    stage = Stage::Countdown;
    secondsLeft = 3;
    mode->setText("录制倒计时");
    time->setNum(secondsLeft);
    time->show();
    speaker->hide();
    mic->hide();
    start->hide();
    adjustSize();
    countdown.start();
}
void RecordHud::positionPointerBadge()
{
    CURSORINFO cursor{sizeof(cursor)};
    if (!GetCursorInfo(&cursor) || !(cursor.flags & CURSOR_SHOWING))
    {
        pointerBadge.hide();
        return;
    }
    const QPoint pos = QCursor::pos();
    auto *screen = QGuiApplication::screenAt(pos);
    if (!screen)
    {
        pointerBadge.hide();
        return;
    }
    const QRect bounds = screen->geometry();
    const int x = pos.x() + 16 + pointerBadge.width() <= bounds.right() + 1 ? pos.x() + 16 : pos.x() - 19;
    const int y = pos.y() + 14 + pointerBadge.height() <= bounds.bottom() + 1 ? pos.y() + 14 : pos.y() - 17;
    if (pointerBadge.pos() != QPoint(x, y))
        pointerBadge.move(x, y);
    if (!pointerBadge.isVisible())
        pointerBadge.show();
}
bool RecordHud::preparing() const
{
    return stage == Stage::Prepare || stage == Stage::Countdown;
}
void RecordHud::cancelPreparation()
{
    if (!preparing())
        return;
    auto callback = std::move(cancelled);
    finish();
    if (callback)
        callback();
}
void RecordHud::displayTime()
{
    const qint64 ms = accumulated + (interval.isValid() ? interval.elapsed() : 0);
    const qint64 s = ms / 1000;
    time->setText(QString("%1:%2").arg(s / 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0')));
    if (interval.isValid())
        dot->setStyleSheet(ms % 1200 < 800 ? "background:#ff5764;border-radius:4px"
                                           : "background:#994651;border-radius:4px");
}
void RecordHud::updateRecording(bool ready, bool paused, bool canStop, const QString &message)
{
    if (stage != Stage::Recording)
        return;
    const bool ticking = ready && !paused;
    pointerBadge.setText(paused ? QStringLiteral("Ⅱ") : QString());
    pointerBadge.setStyleSheet(ticking ? "background:#db3043;border:2px solid white;border-radius:7px" :
                               "background:#ce8c17;color:white;border:1px solid white;border-radius:7px;font:bold 10px Arial");
    if (!canStop)
    {
        followPointer.stop();
        pointerBadge.hide();
    }
    else if (badgeExcluded && !followPointer.isActive())
    {
        positionPointerBadge();
        followPointer.start();
    }
    if (ticking && !interval.isValid())
        interval.start();
    if (!ticking && interval.isValid())
    {
        accumulated += interval.elapsed();
        interval.invalidate();
    }
    mode->setText(!canStop ? "保存中" : paused ? "已暂停" : ready ? "录制中" : "准备中");
    mode->setAccessibleDescription(message);
    pause->setText(paused ? "继续" : "暂停");
    pause->setIcon(hudIcon(paused ? HudIcon::Continue : HudIcon::Pause));
    pause->setAccessibleName(pause->text());
    pause->setEnabled(canStop && (ready || paused));
    stop->setEnabled(canStop);
    dot->setStyleSheet(ticking ? "background:#ff5764;border-radius:4px" : "background:#eeb769;border-radius:4px");
    if (ticking)
        refresh.start();
    else
        refresh.stop();
    displayTime();
    if (exclusionVerified || !isVisible())
        adjustSize();
}
void RecordHud::finish()
{
    stage = Stage::Idle;
    followPointer.stop();
    pointerBadge.hide();
    refresh.stop();
    countdown.stop();
    accumulated = 0;
    interval.invalidate();
    begin = {};
    cancelled = {};
    for (auto &edge : edges)
        if (edge)
            edge->hide();
    hide();
}
void RecordHud::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        drag = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
    }
}
void RecordHud::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton)
        move(event->globalPosition().toPoint() - drag);
}
void RecordHud::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && preparing())
        cancelPreparation();
    else
        QWidget::keyPressEvent(event);
}
void RecordHud::closeEvent(QCloseEvent *event)
{
    event->ignore();
    if (preparing())
        cancelPreparation();
}
bool RecordHud::nativeEvent(const QByteArray &kind, void *message, qintptr *result)
{
    MSG *msg = static_cast<MSG *>(message);
    if (stage == Stage::Recording && !exclusionVerified && isVisible() && msg->message == WM_WINDOWPOSCHANGING)
    {
        WINDOWPOS *requested = reinterpret_cast<WINDOWPOS *>(msg->lParam);
        RECT old{};
        if (GetWindowRect(msg->hwnd, &old) && !(requested->flags & SWP_HIDEWINDOW))
        {
            QRect next = asRectangle(old);
            if (!(requested->flags & SWP_NOMOVE))
                next.moveTopLeft({requested->x, requested->y});
            if (!(requested->flags & SWP_NOSIZE))
                next.setSize({requested->cx, requested->cy});
            if (recordedArea.intersects(next))
            {
                if (auto pos = outsidePosition(recordedArea, next))
                {
                    requested->flags &= ~SWP_NOMOVE;
                    requested->x = pos->x();
                    requested->y = pos->y();
                }
                else
                    requested->flags |= SWP_NOMOVE | SWP_NOSIZE;
            }
        }
    }
    return QWidget::nativeEvent(kind, message, result);
}
