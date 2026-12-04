#include "recordhud.h"
#include "ui/panelstyle.h"
#include "recordclock.h"
#include <dwmapi.h>
#include <utility>
#include <windows.h>

namespace
{
constexpr int countdownSeconds = 3;

enum class HudIcon
{
    Sound,
    Mic,
    Pause,
    Continue,
    Stop
};
const char *hudAccent(bool dark)
{
    if (PanelStyle::theme() == PanelStyle::Theme::Jigui)
        return PanelStyle::softGlow() ? "#9cd9e4" : "#73f4f1";
    if (PanelStyle::theme() == PanelStyle::Theme::Qinglan)
        return dark ? "#c4b7ff" : "#5944c3";
    return dark ? "#a8caff" : "#285bb0";
}
class CountdownNumber final : public QLabel
{
    void paintEvent(QPaintEvent *) override
    {
        const bool dark = PanelStyle::darkTheme();
        const QRectF ring = QRectF(rect()).adjusted(3, 3, -3, -3);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(dark ? "#46566e" : "#d8e3f3"), 3));
        painter.drawEllipse(ring);
        painter.setPen(QPen(QColor(hudAccent(dark)), 3, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(ring, 90 * 16, -360 * 16 * text().toInt() / countdownSeconds);
        painter.setFont(font());
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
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
    else if (icon == HudIcon::Sound || icon == HudIcon::Mic)
        ink = active ? hudAccent(dark) : (dark ? "#aab6c7" : "#5f7088");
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
bool excludeFromCapture(WId id)
{
    const auto window = reinterpret_cast<HWND>(id);
    const auto os = QOperatingSystemVersion::current();
    DWORD affinity = 0;
    constexpr DWORD exclude = 0x11;
    if (os.microVersion() < 19041 || !SetWindowDisplayAffinity(window, exclude))
        return false;
    if (GetWindowDisplayAffinity(window, &affinity) && affinity == exclude)
        return true;
    SetWindowDisplayAffinity(window, WDA_NONE);
    return false;
}
QRect asRectangle(RECT r)
{
    return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
}
QPoint physicalCursor()
{
    POINT cursor{};
    GetCursorPos(&cursor);
    return {cursor.x, cursor.y};
}
QList<MONITORINFO> monitorInfo()
{
    QList<MONITORINFO> monitors;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfoW(monitor, &info))
            reinterpret_cast<QList<MONITORINFO> *>(data)->append(info);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&monitors));
    return monitors;
}
std::optional<QPoint> outsidePosition(const QRect &area, const QRect &bar)
{
    std::optional<QPoint> result;
    qint64 score = std::numeric_limits<qint64>::max();
    for (const auto &monitor : monitorInfo())
    {
        const auto screen = asRectangle(monitor.rcWork);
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

RecordHud::RecordHud(std::function<bool(WId)> exclude)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
    pointerBadge(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                              Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus),
    captureExclusion(exclude ? std::move(exclude) : excludeFromCapture)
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
    controls = new QWidget;
    auto *row = new QHBoxLayout(controls);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    body->addWidget(controls);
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
    for (auto *source : {speaker, mic})
    {
        source->setObjectName("recordingAudioSource");
        source->setCheckable(true);
    }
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
    auto addTimingField = [&](const QString &name, const char *objectName, QRadioButton *first, QRadioButton *second,
                              QWidget *editor) {
        auto *control = new QFrame;
        control->setObjectName(objectName);
        control->setProperty("recordingTimingMode", true);
        control->setAccessibleName(name);
        auto *segments = new QHBoxLayout(control);
        segments->setContentsMargins(3, 3, 3, 3);
        segments->setSpacing(3);
        for (auto *choice : {first, second})
        {
            choice->setCursor(Qt::PointingHandCursor);
            choice->setMinimumHeight(30);
            segments->addWidget(choice, 1);
        }
        first->setChecked(true);

        auto *column = new QVBoxLayout;
        column->setSpacing(4);
        auto *label = new QLabel(name);
        label->setObjectName("recordingFieldLabel");
        label->setBuddy(first);
        column->addWidget(label);
        column->addWidget(control);
        column->addWidget(editor);
        columns->addLayout(column, 1);
        columns->setAlignment(column, Qt::AlignTop);
    };
    startNow = new QRadioButton("马上开始");
    scheduledStart = new QRadioButton("指定时间");
    scheduledStart->setAccessibleDescription("选择录制开始的日期和时间");
    startAt = new QDateTimeEdit;
    startAt->setDisplayFormat("yyyy-MM-dd HH:mm");
    startAt->setAccessibleName("指定开始时间");
    PanelStyle::styleTimeEditor(startAt);
    addTimingField("开始时间", "recordingStartMode", startNow, scheduledStart, startAt);
    unlimitedDuration = new QRadioButton("不限");
    limitedDuration = new QRadioButton("限时");
    unlimitedDuration->setAccessibleDescription("手动停止录制");
    limitedDuration->setAccessibleDescription("按分钟设置录制时长，到时自动保存");
    minutes = new QSpinBox;
    minutes->setButtonSymbols(QAbstractSpinBox::NoButtons);
    minutes->setMinimumHeight(36);
    minutes->setRange(1, std::numeric_limits<int>::max());
    minutes->setSuffix(" 分钟");
    minutes->setAccessibleName("录制分钟数");
    addTimingField("录制时长", "recordingDurationMode", unlimitedDuration, limitedDuration, minutes);
    scheduleError = new QLabel;
    scheduleError->setObjectName("recordingTimeError");
    scheduleError->setWordWrap(true);
    timingLayout->addWidget(scheduleError);
    body->addWidget(timing);
    countdownCard = new QWidget;
    countdownCard->setObjectName("recordingCountdown");
    auto *countdownLayout = new QHBoxLayout(countdownCard);
    countdownLayout->setContentsMargins(2, 2, 2, 2);
    countdownLayout->setSpacing(12);
    countdownNumber = new CountdownNumber;
    countdownNumber->setObjectName("recordingCountdownNumber");
    countdownNumber->setFixedSize(48, 48);
    countdownLayout->addWidget(countdownNumber);
    auto *countdownTitle = new QLabel("即将开始录制");
    countdownTitle->setObjectName("recordingCountdownTitle");
    countdownLayout->addWidget(countdownTitle);
    countdownLayout->addStretch();
    cancelCountdown = new QPushButton("取消");
    cancelCountdown->setAccessibleName("取消倒计时");
    cancelCountdown->setToolTip("取消倒计时 (Esc)");
    cancelCountdown->setCursor(Qt::PointingHandCursor);
    cancelCountdown->setMinimumHeight(34);
    countdownLayout->addWidget(cancelCountdown);
    connect(cancelCountdown, &QPushButton::clicked, this, &RecordHud::cancelPreparation);
    body->addWidget(countdownCard);
    countdownCard->hide();
    connect(scheduledStart, &QRadioButton::toggled, this, &RecordHud::updateTimingFields);
    connect(limitedDuration, &QRadioButton::toggled, this, [this](bool enabled) {
        minutes->setVisible(enabled);
        if (stage == Stage::Prepare)
            fitTimingControls();
    });
    connect(startAt, &QDateTimeEdit::dateTimeChanged, this, [this] {
        if (scheduleError->isVisible())
            updateTimingFields();
    });
    setTabOrder({speaker, mic, startNow, scheduledStart, startAt, unlimitedDuration, limitedDuration, minutes,
                 cancel, start, pause, stop});
    countdown.setInterval(1000);
    countdown.setTimerType(Qt::PreciseTimer);
    connect(&countdown, &QTimer::timeout, this, [this] {
        if (--secondsLeft > 0)
        {
            updateCountdownNumber();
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
    countdownCard->hide();
    controls->show();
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
    controls->layout()->activate();
    controls->updateGeometry();
    fitTimingControls();
}
void RecordHud::styleControls()
{
    const bool dark = PanelStyle::darkTheme();
    const bool qinglan = PanelStyle::theme() == PanelStyle::Theme::Qinglan;
    const bool jigui = PanelStyle::theme() == PanelStyle::Theme::Jigui;
    setStyleSheet(PanelStyle::fieldStylesheet() + QString(
        "QFrame#recordingSurface{background:%1;border:1px solid %2;border-radius:12px;}"
        "QFrame#recordingDivider{background:%2;}"
        "QLabel{color:%3;background:transparent;font-size:13px;}"
        "QLabel#recordingGrip{color:%4;font-size:16px;}"
        "QLabel#recordingFieldLabel{color:%4;font-size:12px;font-weight:600;}"
        "QLabel#recordingTimeError{color:%9;}"
        "QLabel#recordingTime{color:%3;font-family:Consolas;font-size:15px;font-weight:600;}"
        "QLabel#recordingCountdownNumber{font-family:Consolas;font-size:26px;font-weight:600;}"
        "QLabel#recordingCountdownTitle{font-size:15px;font-weight:600;}"
        "QPushButton{background:transparent;color:%3;border:0;outline:0;border-radius:8px;padding:3px 9px;}"
        "QPushButton:enabled:hover{background:%5;}"
        "QPushButton:checked,QPushButton:enabled:pressed{background:%6;}"
        "QPushButton#startRecording{background:#2359ba;color:white;font-weight:600;}"
        "QPushButton#startRecording:hover{background:#1c4b9e;}"
        "QPushButton#startRecording:pressed{background:#163b80;}"
        "QPushButton#stopRecording{background:%8;color:%9;}"
        "QPushButton:disabled{color:%4;}"
        "QPushButton#recordingAudioSource{background:transparent;color:%4;}"
        "QPushButton#recordingAudioSource:enabled:!checked:hover{color:%3;}"
        "QPushButton#recordingAudioSource:checked{color:%7;}"
        "QFrame[recordingTimingMode=true]{background:palette(alternate-base);border-radius:9px;}"
        "QFrame[recordingTimingMode=true] QRadioButton{background:transparent;color:%3;border:0;outline:0;"
        "border-radius:7px;padding:0 8px;spacing:6px;font-size:13px;}"
        "QFrame[recordingTimingMode=true] QRadioButton:hover{background:%5;}"
        "QFrame[recordingTimingMode=true] QRadioButton:checked{background:%1;}"
        "QFrame[recordingTimingMode=true] QRadioButton:pressed{background:%6;}"
        "QFrame[recordingTimingMode=true] QRadioButton::indicator{width:8px;height:8px;background:%4;border:0;border-radius:4px;}"
        "QFrame[recordingTimingMode=true] QRadioButton::indicator:checked{background:%7;}"
        "QSpinBox{padding:0 10px;}")
        .arg(jigui ? "rgba(14,23,39,246)" : qinglan ? (dark ? "rgba(36,44,73,244)" : "rgba(245,247,255,244)") : dark ? "#222c3b" : "#f9fbfe",
             jigui ? "#4a697f" : qinglan ? (dark ? "#66749d" : "#ffffff") : dark ? "#46566e" : "#c4d2e4",
             qinglan || jigui ? "palette(text)" : dark ? "#e8edf6" : "#25364a",
             dark ? "#aab6c7" : "#5f7088", dark ? "#344359" : "#e7eef9", dark ? "#374e70" : "#dce9ff",
             hudAccent(dark), dark ? "#4d3040" : "#fbe7eb", dark ? "#ffbdc6" : "#a03244")
        + (qinglan ? QStringLiteral(
            "QPushButton#startRecording{background:#5944c3;}"
            "QPushButton#startRecording:hover{background:#503ab5;}"
            "QPushButton#startRecording:pressed{background:#473399;}"
            "QPushButton:enabled:hover,QPushButton:checked{background:palette(midlight);}") : QString{})
        + (jigui ? QStringLiteral(
            "QFrame#recordingSurface{border-radius:10px;}"
            "QPushButton:enabled:hover,QPushButton:checked{background:palette(midlight);}"
            "QPushButton#startRecording{background:palette(highlight);color:palette(highlighted-text);}"
            "QPushButton#startRecording:hover{background:#a7f6f7;}"
            "QPushButton#startRecording:pressed{background:#75b6c8;}") : QString{}));
}
void RecordHud::refreshTheme()
{
    if (stage == Stage::Idle)
        return;
    styleControls();
    speaker->setIcon(hudIcon(HudIcon::Sound, speaker->isChecked()));
    mic->setIcon(hudIcon(HudIcon::Mic, mic->isChecked()));
    pause->setIcon(hudIcon(pause->text() == QStringLiteral("继续") ? HudIcon::Continue : HudIcon::Pause));
    stop->setIcon(hudIcon(HudIcon::Stop));
    update();
}
void RecordHud::prepare(const QRect &region, bool sys, bool microphone, std::function<void(RecordingOptions)> callback,
                        std::function<void()> onCancel, QSize outputSize, bool fullScreen,
                        std::function<void()> closeSelection)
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
    setRecordingArea(region, fullScreen);
    options = {};
    begin = std::move(callback);
    cancelled = std::move(onCancel);
    dismissSelection = std::move(closeSelection);
    const auto now = QDateTime::currentDateTime();
    startAt->setDateTime(now.addSecs(300 - now.time().second()).addMSecs(-now.time().msec()));
    minutes->setValue(30);
    startNow->setChecked(true);
    unlimitedDuration->setChecked(true);
    stage = Stage::Prepare;
    speaker->setChecked(sys);
    mic->setChecked(microphone);
    setPreparationSize(outputSize);
    dot->setStyleSheet("background:#ff646e;border-radius:4px");
    updateTimingFields();
    showControls(true);
    speaker->setIcon(hudIcon(HudIcon::Sound, sys));
    mic->setIcon(hudIcon(HudIcon::Mic, microphone));
    pause->setIcon(hudIcon(HudIcon::Pause));
    stop->setIcon(hudIcon(HudIcon::Stop));
    if (!dismissSelection)
        positionBorder(region);
    show();
    keepOutsideCapture = false;
    SetWindowDisplayAffinity(reinterpret_cast<HWND>(winId()), WDA_NONE);
    fitTimingControls();
    raise();
    activateWindow();
    start->setFocus();
}
void RecordHud::setRecordingArea(const QRect &region, bool fullScreen)
{
    recordedArea = region;
    fullDesktop = fullScreen;
    if (fullDesktop)
    {
        fullScreenAnchor = physicalCursor();
        if (auto *display = QGuiApplication::screenAt(QCursor::pos()))
            setScreen(display);
    }
}
void RecordHud::setPreparationSize(QSize outputSize)
{
    mode->setText(outputSize.isEmpty() ? QStringLiteral("录屏 · MP4") :
                  QStringLiteral("MP4 · %1 × %2").arg(outputSize.width()).arg(outputSize.height()));
}
void RecordHud::updatePreparationRegion(const QRect &region, QSize outputSize)
{
    if (stage != Stage::Prepare)
        return;
    recordedArea = region;
    setPreparationSize(outputSize);
    fitTimingControls();
}
void RecordHud::dock()
{
    const auto handle = reinterpret_cast<HWND>(winId());
    const auto &region = recordedArea;
    mode->setToolTip({});
    RECT target{region.left(), region.top(), region.right() + 1, region.bottom() + 1}, bar;
    MONITORINFO m{sizeof(m)};
    const auto monitor = fullDesktop
        ? MonitorFromPoint(POINT{fullScreenAnchor.x(), fullScreenAnchor.y()}, MONITOR_DEFAULTTONEAREST)
        : MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST);
    if (GetMonitorInfoW(monitor, &m) && GetWindowRect(handle, &bar))
    {
        const int w = bar.right - bar.left, h = bar.bottom - bar.top;
        if (fullDesktop)
        {
            const auto work = asRectangle(m.rcWork);
            const int x = qMax(work.left(), work.left() + (work.width() - w) / 2);
            const int y = qMax(work.top(), work.bottom() + 1 - h - 12);
            SetWindowPos(handle, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            mode->setToolTip("全屏录制时可用托盘或录屏快捷键停止");
            return;
        }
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
    constexpr int line = 3;
    const char *outerEdges[] = {"top", "bottom", "left", "right"};
    std::vector<QRect> strips;
    auto append = [&](const QRect &r) {
        strips.emplace_back(r.left() - line, r.top() - line, r.width() + 2 * line, line);
        strips.emplace_back(r.left() - line, r.bottom() + 1, r.width() + 2 * line, line);
        strips.emplace_back(r.left() - line, r.top(), line, r.height());
        strips.emplace_back(r.right() + 1, r.top(), line, r.height());
    };
    if (fullDesktop)
    {
        for (const auto &monitor : monitorInfo())
            append(asRectangle(monitor.rcMonitor).adjusted(line, line, -line, -line));
    }
    else
        append(area);
    edges.resize(qMax(edges.size(), strips.size()));
    for (size_t i = 0; i < strips.size(); ++i)
    {
        auto &edge = edges[i];
        if (!edge)
        {
            edge = std::make_unique<QWidget>(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint);
            edge->setObjectName("recordingEdge");
            edge->setAttribute(Qt::WA_ShowWithoutActivating);
            edge->setStyleSheet(QString("QWidget#recordingEdge{background:#ff8190;border-%1:1px solid #243041;}")
                                    .arg(outerEdges[i % 4]));
        }
        const auto &r = strips[i];
        RECT box{r.x(), r.y(), r.right() + 1, r.bottom() + 1};
        if (!MonitorFromRect(&box, MONITOR_DEFAULTTONULL))
        {
            edge->hide();
            continue;
        }
        HWND h = reinterpret_cast<HWND>(edge->winId());
        if (!fullDesktop || stage != Stage::Recording)
            SetWindowDisplayAffinity(h, WDA_NONE);
        edge->show();
        SetWindowPos(h, HWND_TOPMOST, r.x(), r.y(), r.width(), r.height(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (fullDesktop && stage == Stage::Recording)
            captureExclusion(edge->winId());
    }
    for (size_t i = strips.size(); i < edges.size(); ++i)
        if (edges[i])
            edges[i]->hide();
}
void RecordHud::updateTimingFields()
{
    const bool scheduled = scheduledStart->isChecked();
    startAt->setVisible(scheduled);
    minutes->setVisible(limitedDuration->isChecked());
    scheduleError->hide();
    start->setText(scheduled ? "确认计划" : "开始录制");
    start->setAccessibleName(start->text());
    fitTimingControls();
}
void RecordHud::fitTimingControls()
{
    timing->layout()->activate();
    timing->updateGeometry();
    auto *surface = timing->parentWidget();
    surface->layout()->activate();
    surface->updateGeometry();
    layout()->activate();
    adjustSize();
    if (isVisible() && stage == Stage::Prepare)
        dock();
}
void RecordHud::confirmPreparation()
{
    if (stage != Stage::Prepare)
        return;
    options = {{}, limitedDuration->isChecked() ? qint64(minutes->value()) * 60000 : 0,
               speaker->isChecked(), mic->isChecked()};
    if (scheduledStart->isChecked())
    {
        const auto chosen = startAt->dateTime();
        options.startAt = chosen.addMSecs(-chosen.time().msec() - 1000 * chosen.time().second());
        if (!options.startAt.isValid() || options.startAt <= QDateTime::currentDateTime())
        {
            scheduleError->setText("请选择未来的开始时间。");
            scheduleError->show();
            startAt->setFocus();
            fitTimingControls();
            return;
        }
    }
    if (auto dismiss = std::exchange(dismissSelection, {}))
        dismiss();
    if (options.startAt.isValid())
    {
        auto run = std::move(begin);
        const auto confirmed = options;
        finish();
        if (run)
            run(confirmed);
        return;
    }
    stage = Stage::Countdown;
    secondsLeft = countdownSeconds;
    updateCountdownNumber();
    controls->hide();
    timing->hide();
    countdownCard->show();
    fitTimingControls();
    dock();
    positionBorder(recordedArea);
    cancelCountdown->setFocus();
    countdown.start();
}
void RecordHud::updateCountdownNumber()
{
    countdownNumber->setNum(secondsLeft);
    countdownNumber->setAccessibleName(QString("剩余 %1 秒").arg(secondsLeft));
}
void RecordHud::beginScheduled(const QRect &region, const RecordingOptions &settings, bool fullScreen)
{
    if (stage != Stage::Idle)
        return;
    styleControls();
    setRecordingArea(region, fullScreen);
    options = settings;
    speaker->setChecked(options.speaker);
    mic->setChecked(options.microphone);
    enterRecording();
}
void RecordHud::enterRecording()
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    badgeExcluded = captureExclusion(pointerBadge.winId());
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
    const auto handle = reinterpret_cast<HWND>(winId());
    SetWindowDisplayAffinity(handle, WDA_NONE);
    dock();
    RECT bounds{};
    keepOutsideCapture = GetWindowRect(handle, &bounds) && !recordedArea.intersects(asRectangle(bounds));
    stage = Stage::Recording;
    cancelled = {};
    show();
    if (fullDesktop)
        dock();
    if (!keepOutsideCapture && !captureExclusion(winId()))
        mode->setToolTip("当前桌面无法排除录屏控件，操作栏可能出现在录像中。也可从录屏页或托盘控制。");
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
    if (!keepOutsideCapture)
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
    dismissSelection = {};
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
    if (stage == Stage::Recording && keepOutsideCapture && isVisible() && msg->message == WM_WINDOWPOSCHANGING)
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
