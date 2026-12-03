#include "recordhud.h"
#include "panelstyle.h"
#include "recordclock.h"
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
    const bool dark = PanelStyle::darkTheme();
    QColor ink(dark ? "#edf2fa" : "#2d4161");
    if (icon == HudIcon::Stop)
        ink = dark ? "#ff9ca8" : "#a03244";
    else if (!active)
        ink = dark ? "#aab6c7" : "#5f7088";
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
    setWindowTitle("录屏控制条");
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *surface = new QFrame(this);
    surface->setObjectName("recordingSurface");
    outer->addWidget(surface);
    auto *body = new QVBoxLayout(surface);
    body->setContentsMargins(12, 8, 10, 8);
    body->setSpacing(7);
    auto *row = new QHBoxLayout;
    row->setSpacing(6);
    body->addLayout(row);
    // The left grip and clock remain draggable even when buttons fill the rest of the bar.
    auto *grip = new QLabel("⠿");
    grip->setObjectName("recordingGrip");
    grip->setCursor(Qt::SizeAllCursor);
    row->addWidget(grip);
    dot = new QLabel;
    dot->setFixedSize(7, 7);
    row->addWidget(dot);
    mode = new QLabel("录屏");
    time = new QLabel("00:00");
    time->setObjectName("recordingTime");
    row->addWidget(mode);
    row->addWidget(time);
    row->addStretch();
    auto button = [&](QString label, auto callback) {
        auto *b = new QPushButton(label);
        b->setCursor(Qt::PointingHandCursor);
        b->setAccessibleName(label);
        b->setMinimumHeight(34);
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
    row->addSpacing(4);
    cancel = button("取消", [this] { cancelPreparation(); });
    start = button("开始录制", [this] { confirmPreparation(); });
    start->setObjectName("startRecording");
    pause = button("暂停", [this] {
        if (togglePause)
            togglePause();
    });
    stop = button("停止保存", [this] {
        if (stopRequested)
            stopRequested();
    });
    stop->setObjectName("stopRecording");
    timing = new QWidget;
    auto *timingLayout = new QVBoxLayout(timing);
    timingLayout->setContentsMargins(0, 0, 0, 0);
    timingLayout->setSpacing(6);
    auto *divider = new QFrame;
    divider->setObjectName("recordingDivider");
    divider->setFixedHeight(1);
    timingLayout->addWidget(divider);
    auto *columns = new QHBoxLayout;
    columns->setSpacing(10);
    timingLayout->addLayout(columns);
    auto addTimingField = [&](const QString &name, QComboBox *choice, QWidget *editor) {
        auto *column = new QVBoxLayout;
        column->setSpacing(4);
        auto *label = new QLabel(name);
        label->setObjectName("recordingFieldLabel");
        label->setBuddy(choice);
        choice->setAccessibleName(name);
        column->addWidget(label);
        column->addWidget(choice);
        column->addWidget(editor);
        columns->addLayout(column, 1);
        columns->setAlignment(column, Qt::AlignTop);
    };
    startMode = PanelStyle::choiceBox();
    startMode->addItems({"马上开始", "指定时间"});
    startAt = new QDateTimeEdit;
    startAt->setDisplayFormat("yyyy-MM-dd HH:mm");
    startAt->setAccessibleName("指定开始时间");
    PanelStyle::styleTimeEditor(startAt);
    addTimingField("开始时间", startMode, startAt);
    durationMode = PanelStyle::choiceBox();
    durationMode->addItems({"不限（手动停止）", "按分钟设置"});
    minutes = new QSpinBox;
    minutes->setButtonSymbols(QAbstractSpinBox::NoButtons);
    minutes->setMinimumHeight(36);
    minutes->setRange(1, std::numeric_limits<int>::max());
    minutes->setSuffix(" 分钟");
    minutes->setAccessibleName("录制分钟数");
    addTimingField("录制时长", durationMode, minutes);
    scheduleError = new QLabel;
    scheduleError->setObjectName("recordingTimeError");
    scheduleError->setWordWrap(true);
    timingLayout->addWidget(scheduleError);
    body->addWidget(timing);
    for (auto *choice : {startMode, durationMode})
        connect(choice, &QComboBox::currentIndexChanged, this, &RecordHud::updateTimingFields);
    connect(startAt, &QDateTimeEdit::dateTimeChanged, this, [this] {
        if (scheduleError->isVisible())
            updateTimingFields();
    });
    setTabOrder({speaker, mic, startMode, startAt, durationMode, minutes, cancel, start, pause, stop});
    countdown.setInterval(1000);
    countdown.setTimerType(Qt::PreciseTimer);
    connect(&countdown, &QTimer::timeout, this, [this] {
        if (--secondsLeft > 0)
        {
            time->setNum(secondsLeft);
            return;
        }
        countdown.stop();
        enterRecording();
        auto run = std::move(begin);
        if (run)
            run(options);
    });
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
    timing->setVisible(preparation);
    adjustSize();
}
void RecordHud::styleControls()
{
    const bool dark = PanelStyle::darkTheme();
    setStyleSheet(QString(
        "QFrame#recordingSurface{background:%1;border:1px solid %2;border-radius:12px;}"
        "QFrame#recordingDivider{background:%2;}"
        "QLabel{color:%3;background:transparent;font-size:13px;}"
        "QLabel#recordingGrip{color:%4;font-size:16px;}"
        "QLabel#recordingFieldLabel{color:%4;font-size:12px;font-weight:600;}"
        "QLabel#recordingTimeError{color:%9;}"
        "QLabel#recordingTime{color:%3;font-family:Consolas;font-size:15px;font-weight:600;}"
        "QPushButton{background:transparent;color:%3;border:2px solid transparent;border-radius:8px;padding:3px 9px;}"
        "QPushButton:enabled:hover{background:%5;}"
        "QPushButton:checked,QPushButton:enabled:pressed{background:%6;border-color:%2;}"
        "QPushButton:focus{border-color:%7;}"
        "QPushButton#startRecording{background:#2359ba;color:white;font-weight:600;}"
        "QPushButton#startRecording:hover{background:#1c4b9e;}"
        "QPushButton#startRecording:pressed{background:#163b80;}"
        "QPushButton#startRecording:focus{border-color:#c2d8ff;}"
        "QPushButton#stopRecording{background:%8;color:%9;}"
        "QPushButton:disabled{color:%4;}"
        "QSpinBox{background:palette(alternate-base);color:%3;border:1px solid transparent;border-radius:9px;padding-left:10px;}"
        "QSpinBox:focus{border-color:%7;}")
        .arg(dark ? "#222c3b" : "#f9fbfe", dark ? "#46566e" : "#c4d2e4", dark ? "#e8edf6" : "#25364a",
             dark ? "#aab6c7" : "#5f7088", dark ? "#344359" : "#e7eef9", dark ? "#374e70" : "#dce9ff",
             dark ? "#a8caff" : "#285bb0", dark ? "#4d3040" : "#fbe7eb", dark ? "#ffbdc6" : "#a03244"));
}
void RecordHud::prepare(const QRect &region, bool sys, bool microphone, std::function<void(RecordingOptions)> callback,
                        std::function<void()> onCancel, QSize outputSize)
{
    if (stage != Stage::Idle)
        return;
    styleControls();
    pointerBadge.setText({});
    pointerBadge.setStyleSheet("background:#ce8c17;border:2px solid white;border-radius:7px");
    // The preparation and countdown UI must be visible in a mirrored desktop.
    badgeExcluded = false;
    SetWindowDisplayAffinity(reinterpret_cast<HWND>(pointerBadge.winId()), WDA_NONE);
    positionPointerBadge();
    followPointer.start();
    recordedArea = region;
    options = {};
    begin = std::move(callback);
    cancelled = std::move(onCancel);
    const auto now = QDateTime::currentDateTime();
    startAt->setDateTime(now.addSecs(300 - now.time().second()).addMSecs(-now.time().msec()));
    minutes->setValue(30);
    startMode->setCurrentIndex(0);
    durationMode->setCurrentIndex(0);
    stage = Stage::Prepare;
    speaker->setChecked(sys);
    mic->setChecked(microphone);
    mode->setText(outputSize.isEmpty() ? QStringLiteral("录屏 · MP4") :
                  QStringLiteral("MP4 · %1 × %2").arg(outputSize.width()).arg(outputSize.height()));
    dot->setStyleSheet("background:#ff646e;border-radius:4px");
    showControls(true);
    updateTimingFields();
    speaker->setIcon(hudIcon(HudIcon::Sound, sys));
    mic->setIcon(hudIcon(HudIcon::Mic, microphone));
    pause->setIcon(hudIcon(HudIcon::Pause));
    stop->setIcon(hudIcon(HudIcon::Stop));
    positionBorder(region);
    show();
    exclusionVerified = false;
    SetWindowDisplayAffinity(reinterpret_cast<HWND>(winId()), WDA_NONE);
    dock();
    raise();
    activateWindow();
    start->setFocus();
}
void RecordHud::dock()
{
    const auto handle = reinterpret_cast<HWND>(winId());
    const auto &region = recordedArea;
    mode->setToolTip({});
    RECT target{region.left(), region.top(), region.right() + 1, region.bottom() + 1}, bar;
    MONITORINFO m{sizeof(m)};
    if (GetMonitorInfoW(MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST), &m) && GetWindowRect(handle, &bar))
    {
        const int w = bar.right - bar.left, h = bar.bottom - bar.top;
        const QRect preferred(region.center().x() - w / 2, region.bottom() + 9, w, h);
        const int x =
            qBound(int(m.rcWork.left), preferred.x(), qMax(int(m.rcWork.left), int(m.rcWork.right) - w));
        const int y =
            qBound(int(m.rcWork.top), preferred.y(), qMax(int(m.rcWork.top), int(m.rcWork.bottom) - h - 8));
        auto outside = outsidePosition(region.adjusted(-8, -8, 8, 8), preferred);
        if (!outside)
            outside = outsidePosition(region, preferred);
        const auto position = outside.value_or(QPoint(x, y));
        SetWindowPos(handle, HWND_TOPMOST, position.x(), position.y(), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        if (!outside)
            mode->setToolTip("全屏录制时可用托盘或录屏快捷键停止");
    }
}
void RecordHud::positionBorder(const QRect &area)
{
    // All four strips sit wholly outside the captured physical rectangle, even on displays with negative origins.
    constexpr int line = 3;
    const char *outerEdges[] = {"top", "bottom", "left", "right"};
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
                Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint);
            edge->setObjectName("recordingEdge");
            edge->setAttribute(Qt::WA_ShowWithoutActivating);
            edge->setStyleSheet(QString("QWidget#recordingEdge{background:#ff8190;border-%1:1px solid #243041;}")
                                    .arg(outerEdges[i]));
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
    }
}
void RecordHud::updateTimingFields()
{
    const bool scheduled = startMode->currentIndex() == 1;
    startAt->setVisible(scheduled);
    minutes->setVisible(durationMode->currentIndex() == 1);
    scheduleError->hide();
    start->setText(scheduled ? "确认计划" : "开始录制");
    start->setAccessibleName(start->text());
    adjustSize();
    if (isVisible() && stage == Stage::Prepare)
        dock();
}
void RecordHud::confirmPreparation()
{
    if (stage != Stage::Prepare)
        return;
    options = {{}, durationMode->currentIndex() == 1 ? qint64(minutes->value()) * 60000 : 0,
               speaker->isChecked(), mic->isChecked()};
    if (startMode->currentIndex() == 1)
    {
        const auto chosen = startAt->dateTime();
        options.startAt = chosen.addMSecs(-chosen.time().msec() - 1000 * chosen.time().second());
        if (!options.startAt.isValid() || options.startAt <= QDateTime::currentDateTime())
        {
            scheduleError->setText("请选择未来的开始时间。");
            scheduleError->show();
            startAt->setFocus();
            adjustSize();
            dock();
            return;
        }
        auto run = std::move(begin);
        const auto confirmed = options;
        finish();
        if (run)
            run(confirmed);
        return;
    }
    stage = Stage::Countdown;
    secondsLeft = 3;
    mode->setText("录制倒计时");
    time->setNum(secondsLeft);
    time->show();
    speaker->hide();
    mic->hide();
    start->hide();
    timing->hide();
    adjustSize();
    dock();
    countdown.start();
}
void RecordHud::beginScheduled(const QRect &region, const RecordingOptions &settings)
{
    if (stage != Stage::Idle)
        return;
    styleControls();
    recordedArea = region;
    options = settings;
    speaker->setChecked(options.speaker);
    mic->setChecked(options.microphone);
    enterRecording();
}
void RecordHud::enterRecording()
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    badgeExcluded = excludeFromCapture(reinterpret_cast<HWND>(pointerBadge.winId()));
    if (!badgeExcluded)
    {
        followPointer.stop();
        pointerBadge.hide();
    }
    mode->setText("准备中");
    time->setText(recordingTimeText(0, options.durationMs));
    pause->setIcon(hudIcon(HudIcon::Pause));
    stop->setIcon(hudIcon(HudIcon::Stop));
    speaker->setIcon(hudIcon(HudIcon::Sound, speaker->isChecked()));
    mic->setIcon(hudIcon(HudIcon::Mic, mic->isChecked()));
    pause->setEnabled(false);
    stop->setEnabled(true);
    showControls(false);
    exclusionVerified = false;
    const auto handle = reinterpret_cast<HWND>(winId());
    SetWindowDisplayAffinity(handle, WDA_NONE);
    dock();
    RECT bounds{};
    const bool outside = GetWindowRect(handle, &bounds) && !recordedArea.intersects(asRectangle(bounds));
    if (!outside)
        exclusionVerified = excludeFromCapture(handle);
    stage = Stage::Recording;
    setVisible(outside || exclusionVerified);
    positionBorder(recordedArea);
    DwmFlush();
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
void RecordHud::setRecordingTime(const QString &value)
{
    if (stage == Stage::Recording && time->text() != value)
    {
        const bool sizeChanged = value.size() != time->text().size();
        time->setText(value);
        if (sizeChanged)
            adjustSize();
    }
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
    mode->setText(!canStop ? "保存中" : paused ? "已暂停" : ready ? "录制中" : "准备中");
    mode->setAccessibleDescription(message);
    pause->setText(paused ? "继续" : "暂停");
    pause->setIcon(hudIcon(paused ? HudIcon::Continue : HudIcon::Pause));
    pause->setAccessibleName(pause->text());
    pause->setEnabled(canStop && (ready || paused));
    stop->setEnabled(canStop);
    dot->setStyleSheet(ticking ? "background:#ff5764;border-radius:4px" : "background:#eeb769;border-radius:4px");
    if (exclusionVerified || !isVisible())
        adjustSize();
}
void RecordHud::finish()
{
    stage = Stage::Idle;
    followPointer.stop();
    pointerBadge.hide();
    countdown.stop();
    options = {};
    begin = {};
    cancelled = {};
    for (auto &edge : edges)
        if (edge)
            edge->hide();
    hide();
    setAttribute(Qt::WA_ShowWithoutActivating, false);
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
