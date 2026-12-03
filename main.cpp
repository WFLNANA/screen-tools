#include "builtinplugins.h"
#include "capture.h"
#include "eyes.h"
#include "networkpage.h"
#include "panelstyle.h"
#include "recordhud.h"
#include "releasepage.h"
#include "recordresolution.h"
#include "settingspage.h"
#include "systeminfopage.h"
using PanelStyle::Glyph;
#include "worker.h"
#include <cstring>
#include <dwmapi.h>
#include <functional>
#include <windows.h>
#include <wtsapi32.h>

static UINT showPanelMessage()
{
    static const UINT message = RegisterWindowMessageW(L"DeskTools.ScreenDesk.ShowPanel.5643");
    return message;
}
static QIcon appIcon()
{
    QPixmap image(256, 256);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(4, 4);
    QLinearGradient fill(6, 0, 58, 64);
    fill.setColorAt(0, QColor("#548afa"));
    fill.setColorAt(1, QColor("#2349c5"));
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(QRectF(2, 2, 60, 60), 17, 17);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath corners;
    for (QPointF point : {QPointF(16, 19), QPointF(48, 19), QPointF(16, 45), QPointF(48, 45)})
    {
        corners.moveTo(point + QPointF(point.x() < 32 ? 8 : -8, 0));
        corners.lineTo(point);
        corners.lineTo(point + QPointF(0, point.y() < 32 ? 8 : -8));
    }
    p.drawPath(corners);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(32, 32), 5, 5);
    return QIcon(image);
}
class HoverTipFilter final : public QObject
{
  public:
    using QObject::QObject;
    bool eventFilter(QObject *, QEvent *event) override
    {
        return event->type() == QEvent::ToolTip;
    }
};

class QinglanBanner final : public QWidget
{
  public:
    QinglanBanner()
    {
        setFixedHeight(90);
        auto *content = new QVBoxLayout(this);
        content->setContentsMargins(20, 12, 20, 12);
        content->setSpacing(2);
        auto *heading = new QLabel("截图录屏");
        heading->setObjectName("qinglanHeading");
        auto *description = new QLabel("框选截图、滚动长图与桌面录制");
        description->setObjectName("muted");
        content->addStretch();
        content->addWidget(heading);
        content->addWidget(description);
        content->addStretch();
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        static const QPixmap landscape(":/themes/qinglan-banner.png");
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(box, 16, 16);
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.setClipPath(clip);
        if (!landscape.isNull())
        {
            const qreal scale = qMax(box.width() / landscape.width(), box.height() / landscape.height());
            const QSizeF size = landscape.size() * scale;
            const QPointF origin(box.center().x() - size.width() / 2,
                                 box.top() - (size.height() - box.height()) * 0.12);
            p.drawPixmap(QRectF(origin, size), landscape, QRectF(landscape.rect()));
        }
        const bool dark = PanelStyle::darkTheme();
        QLinearGradient wash(box.topLeft(), box.topRight());
        wash.setColorAt(0, QColor(dark ? "#202744" : "#f2f4ff"));
        wash.setColorAt(0.34, dark ? QColor(32, 39, 68, 238) : QColor(238, 242, 255, 239));
        wash.setColorAt(1, dark ? QColor(38, 49, 87, 126) : QColor(228, 235, 255, 27));
        p.fillRect(box, wash);
        p.setClipping(false);
        p.setPen(QColor(dark ? "#4b567d" : "#fdfdff"));
        p.drawPath(clip);
    }
};

class NavigationButton final : public QPushButton
{
    Glyph graphic;
    bool tabFocused = false;

  public:
    explicit NavigationButton(Glyph glyph) : graphic(glyph)
    {
        setProperty("deskHoverDelegated", true);
        refreshIcon();
    }

    void refreshIcon()
    {
        const QColor normal = PanelStyle::qinglanTheme() ? qApp->palette().color(QPalette::PlaceholderText)
                                                       : QColor(PanelStyle::darkTheme() ? "#c3cfdd" : "#536374");
        const QColor accent = qApp->palette().color(QPalette::Link);
        QIcon artwork;
        artwork.addPixmap(PanelStyle::icon(graphic, false, normal).pixmap(128), QIcon::Normal, QIcon::Off);
        artwork.addPixmap(PanelStyle::icon(graphic, false, accent).pixmap(128), QIcon::Normal, QIcon::On);
        setIcon(artwork);
    }

  protected:
    bool hitButton(const QPoint &point) const override { return rect().contains(point); }

    void initStyleOption(QStyleOptionButton *option) const override
    {
        QPushButton::initStyleOption(option);
        if (!tabFocused && !option->state.testFlag(QStyle::State_KeyboardFocusChange))
            option->state.setFlag(QStyle::State_HasFocus, false);
    }

    void focusInEvent(QFocusEvent *event) override
    {
        tabFocused = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
        QPushButton::focusInEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        tabFocused = false;
        QPushButton::mousePressEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QPushButton::paintEvent(event);
        QStyleOptionButton option;
        initStyleOption(&option);
        if (!option.state.testFlag(QStyle::State_HasFocus))
            return;

        const QColor accent = palette().color(QPalette::Link);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawRoundedRect(QRectF((width() - 16) / 2., height() - 6, 16, 2), 1, 1);
    }
};

class Panel final : public QWidget
{
    enum Page
    {
        CaptureTools,
        Health,
        Settings,
        SystemInfo,
        Network,
        Plugins
    };

    struct RecordingPlan
    {
        RecordingOptions options;
        bool fullScreen;
        QRect area;
        QRegion selectedDisplays;
        QString resolution, directory;
    };

    RecordingClient rec;
    RecordHud hud;
    std::optional<RecordingPlan> recordingPlan;
    bool scheduledSession = false;
    Eyes eyes;
    QSettings cfg;
    QSystemTrayIcon tray;
    QMenu trayMenu;
    TaskbarMetrics taskbarMetrics;
    QStackedWidget *tabs = new QStackedWidget;
    QButtonGroup *navigation = new QButtonGroup(this);
    QLabel *note = new QLabel, *recordState = new QLabel;
    PanelStyle::FolderLabel *where = new PanelStyle::FolderLabel;
    QCheckBox *speaker = PanelStyle::toggle("系统声音"), *mic = PanelStyle::toggle("麦克风"),
              *blue = PanelStyle::toggle("防蓝光模式"), *green = PanelStyle::toggle("豆沙绿护眼"),
              *fullPause = PanelStyle::toggle("全屏暂停护眼");
    QComboBox *mode = PanelStyle::choiceBox();
    QComboBox *resolution = PanelStyle::choiceBox();
    QTimeEdit *from = new QTimeEdit, *until = new QTimeEdit;
    QFrame *timeRow = new QFrame;
    QLabel *docSample = new QLabel;
    QButtonGroup *levels = new QButtonGroup(this);
    QPushButton *startArea = nullptr, *startFull = nullptr, *pauseRecording = nullptr, *stop = nullptr, *openLast = nullptr,
                *cancelPlanButton = nullptr;
    QAction *stopAction = nullptr, *pauseAction = nullptr;
    QString output, last, statusText;
    int strength = 3;
    bool selecting = false, quitting = false, lastActive = false, greenActive = false, wasFull = false;
    QTimer tick, eyeRecovery;
    int eyeRecoveryAttempts = 0;
    bool sessionLocked = false, suspended = false;
    HWND eyeSessionWindow = nullptr;
    HPOWERNOTIFY displayPowerNotification = nullptr;
    SettingsPage *preferences = nullptr;
    ReleasePage *releases = nullptr;
    QHash<int, QPushButton *> shortcutTiles;
    void guard(std::function<void()> fn)
    {
        try
        {
            fn();
        }
        catch (const std::exception &e)
        {
            say(QString::fromUtf8(e.what()));
            showPanel();
        }
    }
    void say(QString s)
    {
        note->setText(s);
        note->setVisible(!s.trimmed().isEmpty());
    }
    void showPanel()
    {
        showNormal();
        raise();
        activateWindow();
    }
    void playRecording(const QString &path)
    {
        const QFileInfo file(path);
        if (!file.isFile())
            say("录像文件已被移动或删除。");
        else if (!QDesktopServices::openUrl(QUrl::fromLocalFile(file.absoluteFilePath())))
            say("无法播放录像，请检查 Windows 的 MP4 默认应用设置。");
    }
    void openOutputDirectory()
    {
        const QDir directory(output);
        if (!directory.exists() && !QDir().mkpath(directory.absolutePath()))
            say("无法创建保存目录，请检查目录权限或更改保存位置。");
        else if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory.absolutePath())))
            say("无法打开保存目录。");
    }
    QPushButton *button(QBoxLayout *row, QString title, std::function<void()> fn, bool accent = false)
    {
        auto *b = new QPushButton(title);
        if (accent)
            b->setObjectName("accent");
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, fn] { guard(fn); });
        return b;
    }
    QVBoxLayout *page(QString name)
    {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *body = new QWidget;
        body->setAutoFillBackground(false);
        scroll->setWidget(body);
        body->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        auto *l = new QVBoxLayout(body);
        l->setContentsMargins(20, 6, 20, 16);
        l->setSpacing(12);
        scroll->setAccessibleName(name);
        tabs->addWidget(scroll);
        return l;
    }
    static QLabel *text(QString name, QString role = "muted")
    {
        auto *w = new QLabel(name);
        w->setObjectName(role);
        w->setWordWrap(true);
        return w;
    }
    static QVBoxLayout *card(QBoxLayout *parent)
    {
        auto *frame = PanelStyle::surfaceCard();
        parent->addWidget(frame);
        auto *l = new QVBoxLayout(frame);
        l->setContentsMargins(16, 12, 16, 12);
        l->setSpacing(8);
        return l;
    }
    void go(Page index)
    {
        const bool changed = tabs->currentIndex() != index;
        tabs->setCurrentIndex(index);
        if (changed && tabs->currentWidget() == releases && releases)
            releases->activate();
        if (auto *b = navigation->button(index))
        {
            b->setChecked(true);
            auto *focused = qobject_cast<QAbstractButton *>(focusWidget());
            if (focused && focused != b && navigation->id(focused) >= 0)
                b->setFocus(Qt::OtherFocusReason);
        }
    }
    void toggleRow(QBoxLayout *box, QString name, QCheckBox *sw)
    {
        auto *r = new QHBoxLayout;
        r->addWidget(text(name, "section"));
        r->addStretch();
        r->addWidget(sw);
        box->addLayout(r);
    }
    QHBoxLayout *row(QVBoxLayout *l)
    {
        auto *r = new QHBoxLayout;
        l->addLayout(r);
        r->setSpacing(10);
        return r;
    }
    void label(QVBoxLayout *l, QString title)
    {
        auto *w = new QLabel(title);
        w->setWordWrap(true);
        l->addWidget(w);
    }
    void recordingUI()
    {
        const bool busy = rec.busy(), pending = recordingPlan.has_value();
        startArea->setEnabled(!busy && !pending);
        startFull->setEnabled(!busy && !pending);
        resolution->setEnabled(!busy && !pending && !hud.preparing());
        stop->setEnabled(rec.capturing());
        stop->setVisible(busy);
        cancelPlanButton->setVisible(pending);
        stopAction->setEnabled(rec.capturing());
        speaker->setEnabled(!busy && !pending);
        mic->setEnabled(!busy && !pending);
        const bool canPause = rec.capturing() && (rec.ready() || rec.paused());
        const QString pauseLabel = rec.paused() ? "继续录制" : "暂停录制";
        pauseRecording->setVisible(rec.capturing());
        pauseRecording->setEnabled(canPause);
        pauseRecording->setText(pauseLabel);
        pauseAction->setEnabled(canPause);
        pauseAction->setText(pauseLabel);
        QString value = pending ? planSummary() : statusText;
        const auto clock = rec.capturing() ? rec.timeText() : QString();
        hud.setRecordingTime(clock);
        if (!clock.isEmpty())
            value += "   " + clock;
        recordState->setText(value);
    }
    QString planSummary() const
    {
        const auto &plan = *recordingPlan;
        const auto duration = plan.options.durationMs > 0
            ? QString("%1 分钟").arg(plan.options.durationMs / 60000) : QStringLiteral("不限时长");
        return QString("%1 开始 · %2 · %3").arg(plan.options.startAt.toLocalTime().toString("yyyy-MM-dd HH:mm"),
            plan.fullScreen ? QStringLiteral("全屏") : QStringLiteral("选区"), duration);
    }
    void clearRecordingPlan(const QString &message, bool notify = false)
    {
        if (!recordingPlan)
            return;
        recordingPlan.reset();
        statusText = message;
        recordingUI();
        if (notify)
            tray.showMessage("定时录屏", message);
    }
    void startRecording(const RecordingPlan &plan, const QRect &area)
    {
        speaker->setChecked(plan.options.speaker);
        mic->setChecked(plan.options.microphone);
        rec.start(area, plan.options.speaker, plan.options.microphone, plan.directory, plan.resolution,
                  plan.options.durationMs);
        recordingUI();
    }
    void checkRecordingPlan(const QDateTime &now)
    {
        if (!recordingPlan || now < recordingPlan->options.startAt)
            return;
        if (sessionLocked || suspended)
        {
            clearRecordingPlan("计划未执行，电脑处于锁屏或睡眠状态。", true);
            return;
        }
        if (recordingPlan->options.startAt.msecsTo(now) > 3000)
        {
            clearRecordingPlan("计划未执行，已错过开始时间。", true);
            return;
        }
        if (selecting || rec.busy() || QApplication::activeModalWidget())
        {
            clearRecordingPlan("计划未执行，到点时简助手正在处理其他操作。", true);
            return;
        }
        auto desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        wchar_t desktopName[32]{};
        const bool desktopAvailable = desktop &&
            GetUserObjectInformationW(desktop, UOI_NAME, desktopName, sizeof desktopName, nullptr) &&
            _wcsicmp(desktopName, L"Default") == 0;
        if (desktop)
            CloseDesktop(desktop);
        if (!desktopAvailable)
        {
            clearRecordingPlan("计划未执行，当前桌面不可录制。", true);
            return;
        }

        QRegion displays;
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT rect, LPARAM data) -> BOOL {
            auto &region = *reinterpret_cast<QRegion *>(data);
            region += QRect(rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&displays));
        const auto &pending = *recordingPlan;
        if (displays.isEmpty() || (!pending.fullScreen && (displays & pending.area) != pending.selectedDisplays))
        {
            clearRecordingPlan("计划未执行，显示器布局已变化。", true);
            return;
        }
        auto plan = std::move(*recordingPlan);
        recordingPlan.reset();
        const QRect area = plan.fullScreen ? displays.boundingRect() : plan.area;
        scheduledSession = true;
        const auto handle = reinterpret_cast<HWND>(winId());
        if (!SetWindowDisplayAffinity(handle, 0x11) || QOperatingSystemVersion::current().microVersion() < 19041)
            hide();
        hud.beginScheduled(area, plan.options, plan.fullScreen);
        startRecording(plan, area);
    }
    void submitRecording(RecordingOptions options, const QRect &area, const QString &preset, bool full,
                         const QRegion &displays, bool reopen)
    {
        RecordingPlan plan{options, full, area, displays, preset, output};
        if (options.startAt.isValid())
        {
            recordingPlan = std::move(plan);
            go(CaptureTools);
            recordingUI();
            tray.showMessage("已安排定时录屏", planSummary());
            if (reopen)
                showPanel();
        }
        else
            guard([this, &plan] { startRecording(plan, plan.area); });
    }
    void capture(bool record, bool full, bool scrolling = false)
    {
        if (selecting || rec.busy())
            return;
        if (record && recordingPlan)
        {
            go(CaptureTools);
            showPanel();
            return;
        }
        selecting = true;
        auto clear = qScopeGuard([this] { selecting = false; });
        hud.cancelPreparation();
        bool reopen = isVisible();
        hide();
        QApplication::processEvents();
        DwmFlush();
        auto restore = qScopeGuard([this, reopen] {
            if (reopen && !rec.busy() && !hud.preparing())
                showPanel();
        });
        DesktopFrame frame = freezeDesktop();
        if (!record)
        {
            ExtractScreenshotText extractText;
            if (releases->screenshotOcrAvailable())
                extractText = [this](QImage image, QWidget &owner) {
                    releases->extractScreenshotText(std::move(image), owner);
                };
            captureScreenshot(frame, output, full, scrolling, extractText);
            return;
        }
        const QString preset = resolution->currentData().toString();
        if (!full)
        {
            const auto region = prepareRecordingRegion(frame, hud, speaker->isChecked(), mic->isChecked(), preset);
            if (region)
            {
                QRegion selectedDisplays;
                for (const auto &monitor : frame.monitors)
                    selectedDisplays += region->area.intersected(monitor.physical);
                submitRecording(region->options, region->area, preset, false, selectedDisplays, reopen);
            }
            return;
        }
        const auto area = frame.bounds;
        hud.prepare(area, speaker->isChecked(), mic->isChecked(),
                    [this, area, preset, reopen](RecordingOptions options) {
                        submitRecording(options, area, preset, true, {}, reopen);
                    },
                    [this, reopen] {
                        recordingUI();
                        if (reopen)
                            showPanel();
                    }, recordResolution(preset).encodedSize(area.size()), true);
        recordingUI();
    }
    bool inPeriod() const
    {
        auto n = QTime::currentTime(), a = from->time(), b = until->time();
        return a == b || (a < b ? (n >= a && n < b) : (n >= a || n < b));
    }
    bool fullscreenOther() const
    {
        HWND fg = GetForegroundWindow();
        if (!fg || fg == GetShellWindow() || IsIconic(fg))
            return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId())
            return false;
        wchar_t type[80]{};
        GetClassNameW(fg, type, 80);
        if (wcscmp(type, L"WorkerW") == 0 || wcscmp(type, L"Progman") == 0 || wcscmp(type, L"Shell_TrayWnd") == 0)
            return false;
        MONITORINFO mon{};
        mon.cbSize = sizeof mon;
        RECT r{};
        if (!GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST), &mon))
            return false;
        if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) && !GetWindowRect(fg, &r))
            return false;
        return r.left <= mon.rcMonitor.left && r.top <= mon.rcMonitor.top && r.right >= mon.rcMonitor.right &&
               r.bottom >= mon.rcMonitor.bottom;
    }
    void queueEyeRecovery()
    {
        if (sessionLocked || suspended ||
            (!blue->isChecked() && !green->isChecked() && !eyes.hasGamma() && !eyes.hasGreen()))
            return;
        // A wake notification can arrive before the driver is ready or has finished resetting its curve.
        eyeRecoveryAttempts = 4;
        eyeRecovery.start(650);
    }
    void applyEyes(bool force, bool refreshDisplay = false)
    {
        if (sessionLocked || suspended)
            return;
        bool fullscreen = fullPause->isChecked() && fullscreenOther();
        bool active = blue->isChecked() && (mode->currentIndex() == 0 || inPeriod()) && !fullscreen;
        bool doc = green->isChecked() && !fullscreen;
        QStringList errors;
        if (force || active != lastActive || (refreshDisplay && (active || eyes.hasGamma())))
        {
            QString msg = eyes.gamma(active ? strength : 0);
            lastActive = active;
            if (active && !eyes.hasGamma() && !refreshDisplay && !eyeRecovery.isActive())
            {
                QSignalBlocker b(blue);
                blue->setChecked(false);
                lastActive = false;
            }
            if (!msg.isEmpty())
                errors << msg;
        }
        if (doc != greenActive || (refreshDisplay && (doc || eyes.hasGreen())))
        {
            auto m = eyes.green(doc);
            greenActive = eyes.hasGreen();
            if (doc && !greenActive)
            {
                QSignalBlocker b(green);
                green->setChecked(false);
            }
            if (!m.isEmpty())
                errors << m;
        }
        if (!errors.isEmpty())
            say(errors.join("；"));
        else if (fullscreen && !wasFull && (blue->isChecked() || green->isChecked()))
            say("全屏期间已暂停护眼");
        else if (force || refreshDisplay || wasFull != fullscreen)
            say({});
        wasFull = fullscreen;
        if (docSample->property("colored").isValid() && docSample->property("colored").toBool() == greenActive)
            return;
        docSample->setProperty("colored", greenActive);
        docSample->setStyleSheet(QString("QLabel{color:#384653;background:%1;border:1px solid "
                                         "#dce3e6;border-radius:9px;padding:10px;font-size:17px;}")
                                     .arg(greenActive ? "#cce8cf" : "#f6f8fa"));
    }
    void saveSchedule()
    {
        cfg.setValue("from", from->time());
        cfg.setValue("until", until->time());
        cfg.setValue("schedule", mode->currentIndex() == 1);
        timeRow->setVisible(mode->currentIndex() == 1);
        applyEyes(false);
    }
    void restoreEyes()
    {
        QString msg = eyes.reset();
        QSignalBlocker b(blue), g(green);
        blue->setChecked(eyes.hasGamma());
        green->setChecked(eyes.hasGreen());
        lastActive = blue->isChecked();
        greenActive = green->isChecked();
        applyEyes(false);
        say(msg.isEmpty() ? "已恢复原色" : msg);
    }
    void recover()
    {
        if (rec.busy())
            return;
        QDir root(output + "/.desk-recordings");
        auto names = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (auto it = names.begin(); it != names.end();)
        {
            if (!QFileInfo(root.filePath(*it + "/video.mkv")).size())
                it = names.erase(it);
            else
                ++it;
        }
        if (names.isEmpty())
        {
            say("当前目录没有待恢复录像");
            return;
        }
        QDialog dialog(this);
        PanelStyle::styleDialog(dialog);
        dialog.setWindowTitle("恢复录像");
        dialog.setMinimumWidth(360);
        auto *layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(20, 18, 20, 18);
        layout->setSpacing(12);
        layout->addWidget(text("选择录制时间", "section"));
        auto *choice = PanelStyle::choiceBox();
        choice->setAccessibleName("录制时间");
        choice->addItems(names);
        layout->addWidget(choice);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok);
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        buttons->button(QDialogButtonBox::Ok)->setText("恢复录像");
        buttons->button(QDialogButtonBox::Ok)->setObjectName("accent");
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);
        if (dialog.exec() == QDialog::Accepted)
        {
            rec.recover(root.filePath(choice->currentText()));
            recordingUI();
        }
    }
    void requestExit()
    {
        if (releases && releases->hasOpenPlugins())
        {
            const QString text = "请先关闭插件窗口，再退出简助手。";
            say(text);
            if (!isVisible())
                tray.showMessage("简助手", text);
            return;
        }
        if (hud.preparing())
            hud.cancelPreparation();
        if (rec.busy())
        {
            if (PanelStyle::confirm(this, "结束录制并退出", "保存当前录像后退出？", "保存并退出"))
            {
                quitting = true;
                rec.stop();
            }
            return;
        }
        if (recordingPlan)
        {
            if (!PanelStyle::confirm(this, "退出简助手", "退出将取消等待中的录屏计划。", "取消计划并退出"))
                return;
            clearRecordingPlan("已取消录屏计划");
        }
        quitting = true;
        qApp->quit();
    }

  public:
    Panel() : tray(appIcon())
    {
        qApp->installEventFilter(new HoverTipFilter(this));
        setWindowTitle("简助手");
        setWindowIcon(appIcon());
        tray.setToolTip("简助手");
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);
        setObjectName("panel");
        setStyleSheet(PanelStyle::stylesheet());
        constexpr int margin = PanelStyle::panelShadowMargin;
        const QSize minimumSize(950 + 2 * margin, 600 + 2 * margin);
        PanelStyle::roundWindow(*this, 19);
        setMinimumSize(minimumSize);
        resize(minimumSize);
        const auto movies = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
        const auto legacyOutput = movies + "/屏幕工具";
        const auto defaultOutput = QDir(legacyOutput).exists() ? legacyOutput : movies + "/简助手";
        output = cfg.value("output", defaultOutput).toString();
        auto *shell = new QVBoxLayout(this);
        shell->setContentsMargins(margin, margin, margin, margin);
        shell->setSpacing(0);
        const auto openFolderShortcut = [this] { guard([this] { openOutputDirectory(); }); };
        const auto lockScreen = [this] {
            if (!LockWorkStation())
                PanelStyle::information(this, "锁屏", "Windows 无法启动锁屏，请稍后重试。", QMessageBox::Warning);
        };
        auto *titleBar = new PanelStyle::TitleBar(this, lockScreen, openFolderShortcut);
        auto *brand = new QWidget;
        brand->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *brandRow = new QHBoxLayout(brand);
        brandRow->setContentsMargins(0, 0, 0, 0);
        brandRow->setSpacing(8);
        auto *logo = new QLabel;
        logo->setObjectName("appLogo");
        logo->setPixmap(windowIcon().pixmap(QSize(20, 20), devicePixelRatioF()));
        brandRow->addWidget(logo);
        brandRow->addWidget(text(windowTitle(), "appTitle"));
        auto *titleRow = static_cast<QHBoxLayout *>(titleBar->layout());
        titleRow->setContentsMargins(8, 0, 12, 0);
        titleRow->insertWidget(0, brand);
        shell->addWidget(titleBar);

        auto *content = new QHBoxLayout;
        content->setSpacing(0);
        shell->addLayout(content, 1);
        auto *side = new QFrame;
        side->setObjectName("sidebar");
        side->setFixedWidth(124);
        content->addWidget(side);
        auto *sideLayout = new QVBoxLayout(side);
        sideLayout->setContentsMargins(0, 0, 0, 0);
        auto *navScroll = new QScrollArea;
        navScroll->setWidgetResizable(true);
        navScroll->setFrameShape(QFrame::NoFrame);
        navScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        navScroll->setStyleSheet("QScrollArea {background: transparent;} QWidget#navigationBody {background: transparent;}");
        auto *navBody = new QWidget;
        navBody->setObjectName("navigationBody");
        navScroll->setWidget(navBody);
        sideLayout->addWidget(navScroll);
        auto *nav = new QVBoxLayout(navBody);
        nav->setContentsMargins(8, 8, 8, 14);
        nav->setSpacing(3);
        auto navItem = [&](Page index, Glyph graphic, QString title) {
            auto *b = new NavigationButton(graphic);
            b->setFocusPolicy(Qt::StrongFocus);
            b->setObjectName("navItem");
            b->setIconSize({22, 22});
            b->setText(title);
            b->setAccessibleName(title);
            b->setCursor(Qt::PointingHandCursor);
            b->setCheckable(true);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            navigation->addButton(b, index);
            nav->addWidget(b);
        };
        navItem(CaptureTools, Glyph::Toolbox, "截图录屏");
        navItem(Health, Glyph::Eye, "健康助手");
        navItem(SystemInfo, Glyph::Activity, "系统信息");
        navItem(Network, Glyph::Network, "网络");
        navItem(Plugins, Glyph::Device, "插件中心");
        nav->addStretch();
        navItem(Settings, Glyph::Settings, "设置");
        auto *body = new QFrame;
        body->setObjectName("panelBody");
        content->addWidget(body, 1);
        auto *root = new QVBoxLayout(body);
        root->setContentsMargins(6, 0, 6, 8);
        root->setSpacing(0);
        auto *updateNotice = new QWidget;
        auto *noticeInset = new QHBoxLayout(updateNotice);
        noticeInset->setContentsMargins(20, 0, 20, 6);
        auto *updateBanner = new QPushButton;
        updateBanner->setObjectName("updateBanner");
        updateBanner->setCursor(Qt::PointingHandCursor);
        updateBanner->setMinimumHeight(42);
        noticeInset->addWidget(updateBanner);
        auto *updateRow = new QHBoxLayout(updateBanner);
        updateRow->setContentsMargins(12, 4, 12, 4);
        auto *updateMessage = text({}, "updateBannerText");
        updateMessage->setTextFormat(Qt::PlainText);
        updateRow->addWidget(updateMessage, 1);
        auto *updateLink = text({}, "updateBannerAction");
        for (auto *caption : {updateMessage, updateLink})
            caption->setAttribute(Qt::WA_TransparentForMouseEvents);
        updateRow->addWidget(updateLink);
        root->addWidget(updateNotice);
        updateNotice->hide();
        root->addWidget(tabs, 1);
        connect(navigation, &QButtonGroup::idClicked, this, [this](int i) { go(static_cast<Page>(i)); });
        auto *home = page("截图录屏");
        auto *banner = new QinglanBanner;
        banner->hide();
        home->addWidget(banner);

        auto *grid = new QGridLayout;
        grid->setSpacing(12);
        home->addLayout(grid, 1);
        grid->setRowStretch(0, 1);
        grid->setColumnStretch(0, 1);
        grid->setColumnStretch(1, 1);
        auto tile = [&](Glyph glyph, const QString &name, const QString &detail, std::function<void()> action,
                        int shortcut = 0) {
            const QString key = shortcut == 1 ? "Ctrl + Alt + A" : shortcut == 2 ? "Ctrl + Alt + R" : "";
            auto *b = PanelStyle::toolCard(glyph, name, detail, shortcut != 0, key);
            if (shortcut)
                shortcutTiles.insert(shortcut, b);
            connect(b, &QPushButton::clicked, this, [this, action] { guard(action); });
            return b;
        };
        grid->addWidget(tile(Glyph::Screenshot, "区域截图", "框选、标注与复制", [this] { capture(false, false); }, 1),
                        0, 0);
        startArea = tile(Glyph::Video, "区域录制", "录制选区画面与声音", [this] { capture(true, false); }, 2);
        grid->addWidget(startArea, 0, 1);
        auto *moreShots = new QHBoxLayout;
        moreShots->setSpacing(12);
        moreShots->addWidget(tile(Glyph::Fullscreen, "全屏截图", "截取所有屏幕", [this] { capture(false, true); }), 1);
        moreShots->addWidget(tile(Glyph::LongShot, "长截图", "滚动拼接长图", [this] { capture(false, false, true); }), 1);
        grid->addLayout(moreShots, 1, 0);
        startFull = tile(Glyph::EntireRecord, "全屏录制", "录制整个桌面", [this] { capture(true, true); });
        grid->addWidget(startFull, 1, 1);

        auto *details = row(home);
        details->setSpacing(12);
        auto *video = card(details);
        video->addWidget(text("录制设置", "cardName"));
        auto *format = row(video);
        auto *labels = new QVBoxLayout;
        labels->setSpacing(3);
        auto *resolutionLabel = text("分辨率", "section");
        resolutionLabel->setBuddy(resolution);
        labels->addWidget(resolutionLabel);
        auto *resolutionHint = text({});
        labels->addWidget(resolutionHint);
        format->addLayout(labels, 1);
        resolution->setAccessibleName("录制分辨率");
        resolution->setMinimumWidth(150);
        for (const auto &option : recordResolutions)
            resolution->addItem(QString::fromUtf8(option.label), QString::fromLatin1(option.key));
        const auto &saved = recordResolution(cfg.value("record/resolution").toString());
        resolution->setCurrentIndex(resolution->findData(QString::fromLatin1(saved.key)));
        auto describe = [this, resolutionHint] {
            const auto bounds = recordResolution(resolution->currentData().toString()).limit;
            const auto hint = bounds.isEmpty() ? QStringLiteral("按录制区域的实际像素输出")
                : QStringLiteral("最高 %1 × %2，较小选区保留原尺寸").arg(bounds.width()).arg(bounds.height());
            resolutionHint->setText(bounds.isEmpty() ? QStringLiteral("按原尺寸录制") : QStringLiteral("超限时等比缩小"));
            resolution->setAccessibleDescription(hint);
        };
        describe();
        connect(resolution, &QComboBox::currentIndexChanged, this, [this, describe] {
            cfg.setValue("record/resolution", resolution->currentData());
            describe();
        });
        format->addWidget(resolution);
        toggleRow(video, "系统声音", speaker);
        toggleRow(video, "麦克风", mic);
        speaker->setChecked(cfg.value("speaker", true).toBool());
        mic->setChecked(cfg.value("mic", false).toBool());
        connect(speaker, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("speaker", x); });
        connect(mic, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("mic", x); });
        auto *files = card(details);
        details->setStretch(0, 1);
        details->setStretch(1, 1);

        auto *current = row(files);
        recordState->setWordWrap(true);
        current->addWidget(text("录制状态", "cardName"));
        current->addStretch();
        pauseRecording = button(current, "暂停录制", [this] { rec.setPaused(!rec.paused()); });
        stop = button(current, "停止并保存", [this] { rec.stop(); });
        cancelPlanButton = button(current, "取消计划", [this] { clearRecordingPlan("已取消录屏计划"); });
        recordState->setObjectName("featureName");
        files->addWidget(recordState, 1);
        auto *actions = row(files);
        openLast = button(actions, "播放上次录像", [this] { playRecording(last); });
        openLast->setIcon(PanelStyle::icon(Glyph::Play));
        last = cfg.value("last").toString();
        openLast->setEnabled(QFileInfo(last).isFile());
        button(actions, "恢复中断录像", [this] { recover(); });
        actions->addStretch();

        auto *saveBox = card(home);
        auto *path = row(saveBox);
        auto *folderMark = new QLabel;
        folderMark->setPixmap(PanelStyle::icon(Glyph::Folder, false, QColor("#d0d0d0")).pixmap(20, 20));
        path->addWidget(folderMark);
        path->addWidget(text("保存位置", "cardName"));
        where->setObjectName("pathLabel");
        where->setPath(output);
        path->addWidget(where, 1);
        auto *openFolder = button(path, "打开", [this] { openOutputDirectory(); });
        openFolder->setAccessibleName("打开保存目录");
        button(path, "更改", [this] {
            if (rec.busy() || hud.preparing())
            {
                say("录制结束后可更改目录");
                return;
            }
            auto dir = QFileDialog::getExistingDirectory(this, "选择保存目录", output);
            if (!dir.isEmpty())
            {
                output = dir;
                cfg.setValue("output", dir);
                where->setPath(dir);
            }
        });
        auto *healthLayout = page("健康助手");
        auto *outer = row(healthLayout);
        healthLayout->setStretchFactor(outer, 1);
        auto *filter = card(outer);
        toggleRow(filter, "防蓝光模式", blue);

        filter->addStretch();
        filter->addWidget(text("强度设置", "section"));
        auto *sr = row(filter);
        sr->setSpacing(3);
        strength = qBound(1, cfg.value("strength", 3).toInt(), 5);
        for (int i = 1; i <= 5; i++)
        {
            auto *b = new QToolButton;
            b->setObjectName("level");
            b->setAccessibleName(QString("强度 %1 档").arg(i));
            b->setCheckable(true);
            b->setText(QString::number(i));
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            b->setIconSize({32, 6});
            auto stripe = [](QColor c) {
                QPixmap pix(64, 12);
                pix.fill(Qt::transparent);
                QPainter p(&pix);
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                p.drawRoundedRect(pix.rect(), 5, 5);
                return pix;
            };
            QIcon bar;
            bar.addPixmap(stripe(QColor("#bbc6dc")), QIcon::Normal, QIcon::Off);
            bar.addPixmap(stripe(QColor("#4a74d8")), QIcon::Normal, QIcon::On);
            b->setIcon(bar);
            levels->addButton(b, i);
            sr->addWidget(b);
            b->setChecked(i == strength);
        }
        connect(levels, &QButtonGroup::idClicked, this, [this](int i) {
            strength = i;
            cfg.setValue("strength", i);
            if (blue->isChecked())
                guard([this] { applyEyes(true); });
        });
        filter->addSpacing(12);
        filter->addWidget(text("开启模式", "section"));
        mode->addItems({"全天开启", "自定义时段"});
        mode->setAccessibleName("开启模式");
        mode->setCurrentIndex(cfg.value("schedule", false).toBool() ? 1 : 0);
        filter->addWidget(mode);
        auto *timeLayout = new QHBoxLayout(timeRow);
        timeLayout->setContentsMargins(0, 0, 0, 0);
        for (auto *w : {from, until})
        {
            PanelStyle::styleTimeEditor(w);
            w->setDisplayFormat("HH:mm");
        }
        from->setAccessibleName("开启时间");
        until->setAccessibleName("结束时间");
        from->setTime(cfg.value("from", QTime(20, 0)).toTime());
        until->setTime(cfg.value("until", QTime(7, 0)).toTime());
        timeLayout->addWidget(from);
        timeLayout->addWidget(text("至"));
        timeLayout->addWidget(until);
        filter->addWidget(timeRow);
        timeRow->setVisible(mode->currentIndex() == 1);
        filter->addStretch();
        auto *eyeActions = row(filter);
        button(eyeActions, "恢复原色", [this] { restoreEyes(); });
        button(eyeActions, "系统夜间模式", [] { QDesktopServices::openUrl(QUrl("ms-settings:nightlight")); });
        auto *doc = card(outer);
        toggleRow(doc, "豆沙绿护眼", green);
        doc->addWidget(text("将使用系统底色的文档背景调为豆沙绿。"));
        doc->addSpacing(7);
        docSample->setText("<span style='font-size:36px;font-family:Georgia'>Aa</span><br>文档底色预览");
        docSample->setAlignment(Qt::AlignCenter);
        docSample->setMinimumHeight(68);
        doc->addWidget(docSample, 1);
        doc->addSpacing(10);
        toggleRow(doc, "全屏暂停护眼", fullPause);
        fullPause->setChecked(cfg.value("fullPause", false).toBool());
        doc->addWidget(text("退出全屏后自动恢复。"));
        outer->setStretch(0, 1);
        outer->setStretch(1, 1);
        connect(blue, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled)
                eyes.allowGammaRetry();
            guard([this] { applyEyes(true); });
        });
        connect(green, &QCheckBox::toggled, this, [this] { guard([this] { applyEyes(false); }); });
        connect(fullPause, &QCheckBox::toggled, this, [this](bool b) {
            cfg.setValue("fullPause", b);
            guard([this] { applyEyes(false); });
        });
        connect(mode, &QComboBox::currentIndexChanged, this, [this] { guard([this] { saveSchedule(); }); });
        for (auto *w : {from, until})
            connect(w, &QTimeEdit::timeChanged, this, [this] { guard([this] { saveSchedule(); }); });
        auto *settingsLayout = page("设置");
        preferences = new SettingsPage(
            settingsLayout, healthLayout, cfg, winId(), this,
            [this, titleBar, home, banner, grid] {
                const bool qinglan = PanelStyle::qinglanTheme();
                banner->setVisible(qinglan);
                home->setSpacing(qinglan ? 8 : 12);
                grid->setVerticalSpacing(qinglan ? 8 : 12);
                setStyleSheet(PanelStyle::stylesheet());
                PanelStyle::styleMenu(trayMenu);
                const QColor normal = qinglan ? qApp->palette().color(QPalette::PlaceholderText)
                    : QColor(PanelStyle::darkTheme() ? "#d1d1d1" : "#535d69");
                for (auto *b : navigation->buttons())
                    static_cast<NavigationButton *>(b)->refreshIcon();
                for (auto *a : trayMenu.actions())
                    if (a->property("deskGlyph").isValid())
                        a->setIcon(PanelStyle::icon(Glyph(a->property("deskGlyph").toInt()), false, normal));
                titleBar->refreshIcons();
                hud.refreshTheme();
                update();
            },
            [this] {
                for (int i : {1, 2})
                {
                    auto *tile = shortcutTiles.value(i);
                    auto *cap = tile->findChild<QLabel *>("keycap");
                    const QString key = preferences->shortcutText(i);
                    cap->setText(key);
                    cap->setVisible(!key.isEmpty());
                }
            },
            [this] { return rec.busy() || hud.preparing() || selecting; },
            [this](QString msg) {
                say(msg);
                if (!isVisible())
                    tray.showMessage("简助手", msg);
            });
        auto *systemInfo = new SystemInfoPage(tabs);
        tabs->addWidget(systemInfo);
        tabs->addWidget(new NetworkPage(tabs));
        releases = new ReleasePage(cfg, [this] {
            if (rec.busy() || hud.preparing() || recordingPlan || selecting || !releases->canRestart() ||
                !ReleasePage::restartForUpdate())
                return false;
            quitting = true;
            qApp->quit();
            return true;
        }, [this](const QString &text) { tray.showMessage("简助手", text); },
        [this] { guard([this] { capture(false, false); }); }, tabs);
        tabs->addWidget(releases);
        releases->addUpdateSettings(settingsLayout,
            [this, updateNotice, updateBanner, updateMessage, updateLink](const QString &version, bool ready) {
                updateNotice->setVisible(!version.isEmpty());
                const QString message = version.isEmpty() ? QString{} :
                    (ready ? QStringLiteral("简助手 %1 已下载") : QStringLiteral("简助手有可用版本 %1")).arg(version);
                if (message == updateMessage->text())
                    return;
                const QString action = ready ? QStringLiteral("重启安装") : QStringLiteral("查看更新");
                updateMessage->setText(message);
                updateLink->setText(action);
                updateBanner->setAccessibleName(message + "，" + action);
                if (updateMessage->isVisible() && tabs->currentIndex() != Settings &&
                    !QApplication::activePopupWidget() && !QApplication::activeModalWidget())
                {
                    QAccessibleEvent announcement(updateBanner, QAccessible::Alert);
                    QAccessible::updateAccessibility(&announcement);
                }
            });
        connect(updateBanner, &QPushButton::clicked, releases, [this, updateBanner] {
            releases->reviewUpdate(*updateBanner);
        });
        systemInfo->sampleReady = [this](const SystemSample &sample) { taskbarMetrics.setSample(sample); };
        preferences->monitorChanged = [this, systemInfo](bool enabled, QList<TaskMetric> items, TaskbarRows rows,
                                                        TaskbarPosition position) {
            if (!enabled && tabs->currentWidget() == systemInfo)
                go(CaptureTools);
            navigation->button(SystemInfo)->setVisible(enabled);
            taskbarMetrics.setMetrics(enabled ? items : QList<TaskMetric>{}, rows, position);
            systemInfo->setSamplingEnabled(enabled);
        };
        auto *notice = new QHBoxLayout;
        notice->setContentsMargins(18, 0, 18, 0);
        note->setObjectName("notice");
        note->setWordWrap(true);
        notice->addWidget(note);
        root->addLayout(notice);
        say({});
        go(CaptureTools);
        trayMenu.setObjectName("trayMenu");
        PanelStyle::styleMenu(trayMenu);
        tray.setContextMenu(&trayMenu);
        auto trayAction = [this](Glyph glyph, const QString &title, auto *target, auto handler) {
            const QColor normal(PanelStyle::darkTheme() ? "#d1d1d1" : "#535d69");
            auto *action = trayMenu.addAction(PanelStyle::icon(glyph, false, normal), title, target, handler);
            action->setProperty("deskGlyph", int(glyph));
            return action;
        };
        trayAction(Glyph::Panel, "打开截图录屏", this, [this] {
            go(CaptureTools);
            showPanel();
        });
        trayMenu.addSeparator();
        auto *shotAction =
            trayAction(Glyph::Screenshot, "区域截图", this, [this] { guard([this] { capture(false, false); }); });
        auto *recordAction =
            trayAction(Glyph::Video, "区域录屏", this, [this] { guard([this] { capture(true, false); }); });
        auto *fullRecordAction =
            trayAction(Glyph::EntireRecord, "全屏录制", this, [this] { guard([this] { capture(true, true); }); });
        auto *cancelRecordAction =
            trayAction(Glyph::Close, "取消录制准备", this, [this] { hud.cancelPreparation(); });
        auto *planInfo = trayMenu.addAction(QString());
        planInfo->setEnabled(false);
        auto *cancelPlanAction = trayAction(Glyph::Close, "取消录屏计划", this,
                                           [this] { clearRecordingPlan("已取消录屏计划", true); });
        pauseAction = trayAction(Glyph::Pause, "暂停录制", this, [this] { rec.setPaused(!rec.paused()); });
        stopAction = trayAction(Glyph::Stop, "停止并保存", this, [this] { rec.stop(); });
        trayAction(Glyph::Eye, "健康助手", this, [this] {
            go(Health);
            showPanel();
        });
        trayMenu.addSeparator();
        trayAction(Glyph::Device, "插件中心", this, [this] {
            go(Plugins);
            showPanel();
        });
        trayAction(Glyph::Folder, "打开保存目录", this, openFolderShortcut);
        trayAction(Glyph::Settings, "设置", this, [this] {
            go(Settings);
            showPanel();
        });
        trayAction(Glyph::Exit, "退出", this, [this] { requestExit(); });
        connect(&trayMenu, &QMenu::aboutToShow, this,
                [this, shotAction, recordAction, fullRecordAction, cancelRecordAction, planInfo, cancelPlanAction] {
            const bool busy = rec.busy(), preparing = hud.preparing(), available = !busy && !selecting;
            const bool pending = recordingPlan.has_value();
            shotAction->setEnabled(available);
            recordAction->setVisible(!busy && !pending);
            recordAction->setEnabled(available);
            fullRecordAction->setVisible(!busy && !pending);
            fullRecordAction->setEnabled(available);
            auto keyLabel = [this](QString text, int id) {
                QString key = preferences->shortcutText(id);
                return key.isEmpty() ? text : text + "\t" + key;
            };
            shotAction->setText(keyLabel("区域截图", 1));
            recordAction->setText(preparing ? "区域录屏" : keyLabel("区域录屏", 2));
            cancelRecordAction->setVisible(preparing);
            cancelRecordAction->setText(keyLabel("取消录制准备", 2));
            planInfo->setVisible(pending);
            if (pending)
                planInfo->setText(planSummary());
            cancelPlanAction->setVisible(pending);
            stopAction->setText(keyLabel("停止并保存", 2));
            pauseAction->setVisible(busy);
            stopAction->setVisible(busy);
        });
        connect(&tray, &QSystemTrayIcon::activated, this, [this](auto why) {
            if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick)
            {
                if (rec.capturing())
                    go(CaptureTools);
                showPanel();
            }
        });
        tray.show();
        hud.sourcesChanged = [this](bool system, bool microphone) { rec.setSources(system, microphone); };
        hud.togglePause = [this] { rec.setPaused(!rec.paused()); };
        hud.stopRequested = [this] { rec.stop(); };
        rec.status = [this](QString s) {
            SetWindowDisplayAffinity(reinterpret_cast<HWND>(winId()), 0x11);
            hud.updateRecording(rec.ready(), rec.paused(), rec.capturing(), s);
            if (s.contains("声源") || s.contains("系统声音：") || s.contains("麦克风："))
                tray.showMessage("录屏声音", s);
            statusText = s;
            recordingUI();
        };
        rec.done = [this](QString path, QString msg) {
            const bool fromPlan = std::exchange(scheduledSession, false);
            hud.finish();
            SetWindowDisplayAffinity(reinterpret_cast<HWND>(winId()), WDA_NONE);
            if (!path.isEmpty())
            {
                last = path;
                cfg.setValue("last", path);
                openLast->setEnabled(true);
                statusText = "已保存  " + QFileInfo(path).fileName();
            }
            else
                statusText = "录制未完成";
            recordingUI();
            say(msg.left(500));
            if (quitting)
            {
                if (!msg.isEmpty())
                    PanelStyle::information(this, "录制结果", msg.left(500));
                qApp->quit();
            }
            else if (path.isEmpty() && (rec.automaticStop() || fromPlan))
            {
                tray.showMessage("录屏", msg.isEmpty() ? statusText : msg.left(240));
            }
            else
            {
                go(CaptureTools);
                showPanel();
            }
        };
        statusText = "等待录制";
        recordingUI();
        guard([this] {
            auto e = eyes.reset();
            if (!e.isEmpty())
                say(e);
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
            try
            {
                eyes.reset();
            }
            catch (...)
            {
            }
        });
        preferences->restore();
        connect(&tick, &QTimer::timeout, this, [this] {
            const auto now = QDateTime::currentDateTime();
            checkRecordingPlan(now);
            recordingUI();
            preferences->tick(now);
            guard([this] { applyEyes(false); });
        });
        tick.start(1000);
        connect(&eyeRecovery, &QTimer::timeout, this, [this] {
            if (--eyeRecoveryAttempts == 0)
                eyeRecovery.stop();
            guard([this] { applyEyes(false, true); });
        });
        PanelStyle::enablePanelResize(*this);
        if (QGuiApplication::platformName() == "windows")
        {
            const auto hwnd = reinterpret_cast<HWND>(winId());
            if (WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION))
                eyeSessionWindow = hwnd;
            displayPowerNotification =
                RegisterPowerSettingNotification(hwnd, &GUID_SESSION_DISPLAY_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE);
        }
    }
    ~Panel()
    {
        if (displayPowerNotification)
            UnregisterPowerSettingNotification(displayPowerNotification);
        if (eyeSessionWindow)
            WTSUnRegisterSessionNotification(eyeSessionWindow);
        delete preferences;
    }
    void closeEvent(QCloseEvent *e) override
    {
        if (quitting)
        {
            e->accept();
            return;
        }
        if (tray.isSystemTrayAvailable())
        {
            hide();
            e->ignore();
        }
        else
        {
            e->ignore();
            requestExit();
        }
    }
    bool nativeEvent(const QByteArray &kind, void *message, qintptr *result) override
    {
        auto *m = static_cast<MSG *>(message);
        if (m->message && m->message == showPanelMessage())
        {
            QTimer::singleShot(0, this, [this] { showPanel(); });
            *result = 0;
            return true;
        }
        if (m->message == WM_HOTKEY)
        {
            int id = preferences ? preferences->actionForRegistration(int(m->wParam)) : 0;
            if (!id || preferences->captureRegisteredShortcut(id))
            {
                *result = 0;
                return true;
            }
            QTimer::singleShot(0, this, [this, id] {
                guard([this, id] {
                    if (id == 2 && hud.preparing())
                        hud.cancelPreparation();
                    else if (id == 2 && rec.busy())
                        rec.stop();
                    else
                        capture(id == 2, false);
                });
            });
            *result = 0;
            return true;
        }
        if (m->message == WM_WTSSESSION_CHANGE)
        {
            if (m->wParam == WTS_SESSION_LOCK)
            {
                sessionLocked = true;
                eyeRecovery.stop();
            }
            else if (m->wParam == WTS_SESSION_UNLOCK)
            {
                if (sessionLocked && recordingPlan && recordingPlan->options.startAt <= QDateTime::currentDateTime())
                    clearRecordingPlan("计划未执行，开始时间已在锁屏期间错过。", true);
                sessionLocked = false;
                queueEyeRecovery();
            }
        }
        if (m->message == WM_POWERBROADCAST)
        {
            if (m->wParam == PBT_APMSUSPEND || m->wParam == PBT_APMRESUMEAUTOMATIC ||
                m->wParam == PBT_APMRESUMESUSPEND)
            {
                if (suspended && m->wParam != PBT_APMSUSPEND && recordingPlan &&
                    recordingPlan->options.startAt <= QDateTime::currentDateTime())
                    clearRecordingPlan("计划未执行，开始时间已在睡眠期间错过。", true);
                suspended = m->wParam == PBT_APMSUSPEND;
                if (suspended)
                    eyeRecovery.stop();
                else
                    queueEyeRecovery();
                *result = TRUE;
                return true;
            }
            if (m->wParam == PBT_POWERSETTINGCHANGE && m->lParam)
            {
                const auto *setting = reinterpret_cast<const POWERBROADCAST_SETTING *>(m->lParam);
                if (setting->PowerSetting == GUID_SESSION_DISPLAY_STATUS && setting->DataLength == sizeof(DWORD))
                {
                    DWORD state;
                    std::memcpy(&state, setting->Data, sizeof state);
                    if (state == PowerMonitorOn)
                        queueEyeRecovery();
                    *result = TRUE;
                    return true;
                }
            }
        }
        if (m->message == WM_DISPLAYCHANGE)
            queueEyeRecovery();
        return PanelStyle::panelResizeEvent(*this, message, result) || QWidget::nativeEvent(kind, message, result);
    }
};
int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc == 2 && QByteArray(argv[1]) == "--record-worker")
    {
        QCoreApplication worker(argc, argv);
        return recordingWorker(worker);
    }
    QApplication a(argc, argv);
    a.setOrganizationName("DeskTools");
    a.setApplicationName("ScreenDesk");
    a.setApplicationDisplayName("简助手");
    a.setApplicationVersion(QStringLiteral(DESKTOOLS_VERSION));
    a.setWindowIcon(appIcon());
    a.setStyle("Fusion");
    a.setFont(QFont("Microsoft YaHei UI", 10));
    const auto arguments = a.arguments();
    if (arguments.value(1) == "--builtin-plugin")
        return runBuiltinPlugin(arguments.value(2), arguments.value(3) == "dark",
                                arguments.value(4) == "--data-dir" ? arguments.value(5) : QString{},
                                arguments.value(6) == "--qinglan");
    a.setQuitOnLastWindowClosed(false);
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\DeskTools.ScreenDesk.5643");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        HWND w = FindWindowW(nullptr, L"简助手");
        if (!w)
            w = FindWindowW(nullptr, L"屏幕工具");
        if (w && !a.arguments().contains("--startup"))
        {
            DWORD processId = 0;
            GetWindowThreadProcessId(w, &processId);
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
            if (process)
            {
                wchar_t path[32768];
                DWORD length = 32768;
                bool other = QueryFullProcessImageNameW(process, 0, path, &length) &&
                             QString::compare(QDir::fromNativeSeparators(QString::fromWCharArray(path, int(length))),
                                              QCoreApplication::applicationFilePath(), Qt::CaseInsensitive) != 0;
                CloseHandle(process);
                if (other)
                {
                    PanelStyle::information(nullptr, "简助手",
                                            "另一版本正在运行。请先从系统托盘退出旧版，再打开此版本。");
                    CloseHandle(mutex);
                    return 0;
                }
            }
            AllowSetForegroundWindow(processId);
            PostMessageW(w, showPanelMessage(), 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }
    QPalette palette = a.style()->standardPalette();
    palette.setColor(QPalette::Window, Qt::white);
    palette.setColor(QPalette::WindowText, QColor("#20283b"));
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::Text, QColor("#20283b"));
    palette.setColor(QPalette::Highlight, QColor("#345fcd"));
    a.setPalette(palette);
    Panel panel;
    panel.setObjectName("panel");
    if (!a.arguments().contains("--startup") || !QSystemTrayIcon::isSystemTrayAvailable())
        panel.show();
    QTimer::singleShot(0, &panel, &ReleasePage::acknowledgeStartup);
    int r = a.exec();
    if (mutex)
        CloseHandle(mutex);
    return r;
}
