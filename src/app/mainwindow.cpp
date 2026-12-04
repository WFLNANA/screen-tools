#include "mainwindow.h"
#include "toolbox.h"
#include "capture/capture.h"
#include "capture/recordingregion.h"
#include "display/eyes.h"
#include "network/networkpage.h"
#include "plugins/releasepage.h"
#include "recording/recordhud.h"
#include "recording/recordresolution.h"
#include "recording/worker.h"
#include "settings/settingspage.h"
#include "system/systeminfopage.h"
#include "system/taskbarmetrics.h"
#include "ui/notification.h"
#include "ui/panelstyle.h"
#include <cstring>
#include <exception>
#include <functional>
#include <optional>
#include <utility>
#include <windows.h>
#include <dwmapi.h>
#include <wtsapi32.h>

namespace
{
using PanelStyle::Glyph;
using PanelStyle::Notification;

class HoverTipFilter final : public QObject
{
  public:
    using QObject::QObject;
    bool eventFilter(QObject *widget, QEvent *event) override
    {
        return event->type() == QEvent::ToolTip && !widget->property("deskAllowTooltip").toBool();
    }
};

class ThemeBanner final : public QWidget
{
    QLabel *description;

  public:
    ThemeBanner()
    {
        auto *content = new QVBoxLayout(this);
        content->setContentsMargins(PanelStyle::pageInset, PanelStyle::controlGap,
                                    PanelStyle::pageInset, PanelStyle::controlGap);
        content->setSpacing(PanelStyle::textGap);
        auto *heading = new QLabel("截图录屏");
        heading->setObjectName("themeHeading");
        description = new QLabel;
        description->setObjectName("bannerCaption");
        content->addStretch();
        content->addWidget(heading);
        content->addWidget(description);
        content->addStretch();
    }

    void refreshTheme(bool compact)
    {
        const bool jigui = PanelStyle::theme() == PanelStyle::Theme::Jigui;
        setFixedHeight(compact ? 76 : 96);
        description->setText(jigui ? "框选截图、拼接长图、录制桌面" : "框选截图、滚动长图与桌面录制");
        setVisible(true);
        update();
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        const PanelStyle::ThemeTokens &t = PanelStyle::tokens();
        static const QPixmap landscape(":/themes/qinglan-banner.png");
        static const QPixmap station(":/themes/jigui-banner.png");
        const bool jigui = PanelStyle::theme() == PanelStyle::Theme::Jigui;
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        const int radius = t.radiusCard;
        clip.addRoundedRect(box, radius, radius);
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.setClipPath(clip);
        if (t.bannerArtwork)
        {
            const auto &artwork = jigui ? station : landscape;
            if (!artwork.isNull())
            {
                const qreal scale = qMax(box.width() / artwork.width(), box.height() / artwork.height());
                const QSizeF size = artwork.size() * scale;
                const QPointF origin(box.center().x() - size.width() / 2,
                                     box.top() - (size.height() - box.height()) * (jigui ? 0.5 : 0.12));
                p.drawPixmap(QRectF(origin, size), artwork, QRectF(artwork.rect()));
            }
        }
        QLinearGradient wash(box.topLeft(), box.topRight());
        wash.setColorAt(0, t.bannerFrom);
        wash.setColorAt(.42, t.bannerMid);
        wash.setColorAt(1, t.bannerTo);
        p.fillRect(box, wash);
        if (!t.bannerArtwork)
        {
            // A cropped landscape inside a desktop window illustrates the capture action.
            const QColor ink = PanelStyle::theme() == PanelStyle::Theme::Classic ? t.bannerMarkB : t.link;
            p.save();
            p.setClipRect(box.adjusted(qMax(246., box.width() * .48), 0, 0, 0), Qt::IntersectClip);
            p.translate(box.right() - 28, box.center().y());
            const qreal scale = box.height() / 99.;
            p.scale(scale, scale);
            QColor grid = ink;
            grid.setAlpha(66);
            p.setPen(Qt::NoPen);
            p.setBrush(grid);
            for (int x = -270; x <= 30; x += 12)
                for (int y = -48; y < 50; y += 12)
                    p.drawEllipse(QPointF(x, y), .85, .85);
            const QRectF viewport(-155, -31, 133, 64);
            QColor glass = ink;
            glass.setAlpha(30);
            p.setBrush(glass);
            p.setPen(QPen(grid, 1));
            p.drawRoundedRect(viewport.translated(12, -9), 6, 6);
            p.setPen(QPen(ink, 1.4));
            p.drawRoundedRect(viewport, 6, 6);
            p.drawLine(QPointF(-154,-20), QPointF(-23,-20));
            p.setBrush(ink);
            for (int x : {-147, -142, -137})
                p.drawEllipse(QPointF(x, -25), 1, 1);
            p.setBrush(glass);
            const QPolygonF hills{{-141,22},{-117,-4},{-100,13},{-86,-1},{-63,22}};
            p.drawPolygon(hills);
            p.drawEllipse(QPointF(-69,-8), 4, 4);
            const QRectF crop(-123,-10,87,37);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(ink, 1, Qt::DashLine));
            p.drawRect(crop);
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            for (QPointF corner : {crop.topLeft(), crop.bottomLeft(), crop.topRight(), crop.bottomRight()})
                p.drawRect(QRectF(corner - QPointF(2,2), QSizeF(4,4)));
            p.drawPolygon(QPolygonF{{-33,24},{-30,40},{-26,35},{-20,34}});
            p.restore();
        }
        p.setBrush(Qt::NoBrush);
        p.setClipping(false);
        p.setPen(t.bannerBorder);
        p.drawPath(clip);
    }
};

class DocumentPreview final : public QWidget
{
    bool green = false;

  public:
    DocumentPreview()
    {
        setAccessibleName("文档底色预览");
        setMinimumHeight(104);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setGreen(bool enabled)
    {
        if (green != enabled)
        {
            green = enabled;
            update();
        }
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto &t = PanelStyle::tokens();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(t.alternateBase);
        p.drawRoundedRect(QRectF(rect()), 9, 9);
        const qreal left = width() / 2. - 94;
        const QRectF sheet(left, height() / 2. - 32, 78, 64);
        p.setBrush(t.divider);
        p.drawRoundedRect(sheet.translated(4, 3), 4, 4);
        p.setPen(QPen(t.surfaceBorder, 1));
        p.setBrush(green ? QColor("#cce8cf") : QColor(Qt::white));
        p.drawRoundedRect(sheet, 4, 4);
        QFont sample("Georgia");
        sample.setPixelSize(23);
        p.setFont(sample);
        p.setPen(QColor("#344658"));
        p.drawText(sheet.adjusted(10, 4, -4, -22), Qt::AlignVCenter, "Aa");
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#b2bfc3"));
        for (int i = 0; i < 2; ++i)
            p.drawRoundedRect(QRectF(left + 11, sheet.top() + 41 + 6 * i, 52 - i * 16, 2), 1, 1);
        p.setFont(font());
        p.setPen(t.placeholder);
        p.drawText(QRectF(sheet.right() + 16, 0, 100, height()), Qt::AlignLeft | Qt::AlignVCenter, accessibleName());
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
        const QColor normal = PanelStyle::tokens().iconInk;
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
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor accent = palette().color(QPalette::Link);
        if (isChecked())
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(accent);
            painter.drawRoundedRect(QRectF(0, (height() - 16) / 2., 3, 16), 1.5, 1.5);
        }
        if (option.state.testFlag(QStyle::State_HasFocus))
        {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(accent, 1.5));
            painter.drawRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), 6, 6);
        }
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
        Plugins,
        ToolboxTools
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
    QLabel *recordState = new QLabel;
    Notification notifications;
    PanelStyle::FolderLabel *where = new PanelStyle::FolderLabel;
    QCheckBox *speaker = PanelStyle::toggle("系统声音"), *mic = PanelStyle::toggle("麦克风"),
              *blue = PanelStyle::toggle("防蓝光模式"), *green = PanelStyle::toggle("豆沙绿护眼"),
              *fullPause = PanelStyle::toggle("全屏暂停护眼");
    QComboBox *mode = PanelStyle::choiceBox();
    QComboBox *resolution = PanelStyle::choiceBox();
    QTimeEdit *from = new QTimeEdit, *until = new QTimeEdit;
    QFrame *timeRow = new QFrame;
    DocumentPreview *docSample = new DocumentPreview;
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
    Toolbox *toolbox = nullptr;
    QHash<int, QPushButton *> shortcutTiles;
    ThemeBanner *captureBanner = nullptr;
    void guard(std::function<void()> fn)
    {
        try
        {
            fn();
        }
        catch (const std::exception &e)
        {
            say(QString::fromUtf8(e.what()), Notification::Tone::Warning);
            showPanel();
        }
    }
    void say(const QString &message, Notification::Tone tone = Notification::Tone::Info)
    {
        notifications.showMessage(message, tone);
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
        l->setContentsMargins(PanelStyle::pageInset, PanelStyle::controlGap,
                             PanelStyle::pageInset, PanelStyle::cardInset);
        l->setSpacing(PanelStyle::cardGap);
        if (name != "截图录屏")
            l->addWidget(text(name, "pageTitle"));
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
        l->setContentsMargins(PanelStyle::cardInset, PanelStyle::cardGap,
                             PanelStyle::cardInset, PanelStyle::cardGap);
        l->setSpacing(PanelStyle::controlGap);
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
        r->setSpacing(PanelStyle::controlGap);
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
    void runToolbox(Toolbox::Tool tool)
    {
        if (selecting || sessionLocked || suspended || quitting || QApplication::activeModalWidget())
            return;
        if (rec.busy() || hud.preparing())
        {
            say("请先结束当前录制或录制准备。", Notification::Tone::Warning);
            return;
        }
        selecting = true;
        const bool reopen = isVisible() && !isMinimized();
        const bool activate = isActiveWindow();
        bool leaveHidden = false;
        const auto restore = qScopeGuard([this, reopen, activate, &leaveHidden] {
            selecting = false;
            if (!reopen || leaveHidden || quitting || sessionLocked || suspended)
                return;
            if (activate)
                showPanel();
            else
            {
                const bool previous = testAttribute(Qt::WA_ShowWithoutActivating);
                setAttribute(Qt::WA_ShowWithoutActivating, true);
                show();
                setAttribute(Qt::WA_ShowWithoutActivating, previous);
            }
        });
        if (auto *popup = QApplication::activePopupWidget())
            popup->close();
        if (reopen)
            hide();
        QApplication::processEvents();
        if (!quitting && !sessionLocked && !suspended)
            leaveHidden = toolbox->run(tool);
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
        notifications.dismiss();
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
            say(errors.join("；"), Notification::Tone::Warning);
        else if (fullscreen && !wasFull && (blue->isChecked() || green->isChecked()))
            say("全屏期间已暂停护眼");
        wasFull = fullscreen;
        docSample->setGreen(greenActive);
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
        say(msg.isEmpty() ? "已恢复原色" : msg,
            msg.isEmpty() ? Notification::Tone::Success : Notification::Tone::Warning);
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
            say("请先关闭插件窗口，再退出简助手。", Notification::Tone::Warning);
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
        toolbox->releasePins();
        qApp->quit();
    }

    void setupTray(const std::function<void()> &openFolderShortcut)
    {
        trayMenu.setObjectName("trayMenu");
        PanelStyle::styleMenu(trayMenu);
        tray.setContextMenu(&trayMenu);
        auto trayAction = [this](Glyph glyph, const QString &title, auto *target, auto handler) {
            const QColor normal(PanelStyle::tokens().iconInk);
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
        trayAction(Glyph::Toolbox, "工具箱", this, [this] {
            go(ToolboxTools);
            showPanel();
        });
        auto *pinAction = trayAction(Glyph::Pin, "置顶其它应用", this, [this] {
            QTimer::singleShot(0, this, [this] { runToolbox(Toolbox::Tool::PinWindow); });
        });
        auto *colorAction = trayAction(Glyph::Pipette, "颜色拾取", this, [this] {
            QTimer::singleShot(0, this, [this] { runToolbox(Toolbox::Tool::PickColor); });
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
                [this, shotAction, recordAction, fullRecordAction, cancelRecordAction, planInfo, cancelPlanAction,
                 pinAction, colorAction] {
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
            shotAction->setText(keyLabel("区域截图", SettingsPage::CaptureShortcut));
            recordAction->setText(preparing ? "区域录屏" : keyLabel("区域录屏", SettingsPage::RecordShortcut));
            pinAction->setText(keyLabel("置顶其它应用", SettingsPage::PinShortcut));
            colorAction->setText(keyLabel("颜色拾取", SettingsPage::ColorShortcut));
            const bool toolsAvailable = available && !preparing && !sessionLocked && !suspended && !quitting;
            pinAction->setEnabled(toolsAvailable);
            colorAction->setEnabled(toolsAvailable);
            cancelRecordAction->setVisible(preparing);
            cancelRecordAction->setText(keyLabel("取消录制准备", SettingsPage::RecordShortcut));
            planInfo->setVisible(pending);
            if (pending)
                planInfo->setText(planSummary());
            cancelPlanAction->setVisible(pending);
            stopAction->setText(keyLabel("停止并保存", SettingsPage::RecordShortcut));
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
    }

    void connectRecordingControls()
    {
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
                say(msg.left(500));
            }
        };
    }

  public:
    Panel() : tray(QApplication::windowIcon())
    {
        qApp->installEventFilter(new HoverTipFilter(this));
        setWindowTitle("简助手");
        setWindowIcon(QApplication::windowIcon());
        tray.setToolTip("简助手");
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);
        setObjectName("panel");
        setStyleSheet(PanelStyle::stylesheet());
        constexpr int margin = PanelStyle::panelShadowMargin;
        PanelStyle::roundWindow(*this, 19);
        setMinimumSize(620 + 2 * margin, 440 + 2 * margin);
        const QSize preferred(992 + 2 * margin, 660 + 2 * margin);
        resize(preferred.boundedTo(screen()->availableGeometry().size()));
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
        titleRow->setContentsMargins(18, 0, 12, 0);
        titleRow->insertWidget(0, brand);
        shell->addWidget(titleBar);
        notifications.attachTo(*titleBar);

        auto *content = new QHBoxLayout;
        content->setSpacing(0);
        shell->addLayout(content, 1);
        auto *side = new QFrame;
        side->setObjectName("sidebar");
        side->setFixedWidth(138);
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
        nav->setContentsMargins(10, 12, 10, 14);
        nav->setSpacing(PanelStyle::textGap);
        auto navItem = [&](Page index, Glyph graphic, QString title) {
            auto *b = new NavigationButton(graphic);
            b->setFocusPolicy(Qt::StrongFocus);
            b->setObjectName("navItem");
            b->setIconSize({20, 20});
            b->setText(title);
            b->setAccessibleName(title);
            b->setCursor(Qt::PointingHandCursor);
            b->setCheckable(true);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            navigation->addButton(b, index);
            nav->addWidget(b);
        };
        navItem(CaptureTools, Glyph::Screenshot, "截图录屏");
        navItem(ToolboxTools, Glyph::Toolbox, "工具箱");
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
        root->setContentsMargins(0, 0, 0, 8);
        root->setSpacing(0);
        auto *updateNotice = new QWidget;
        auto *noticeInset = new QHBoxLayout(updateNotice);
        noticeInset->setContentsMargins(PanelStyle::pageInset, 0, PanelStyle::pageInset, 6);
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
        captureBanner = new ThemeBanner;
        captureBanner->hide();
        home->addWidget(captureBanner);

        auto *primaryTools = PanelStyle::adaptiveRow(*home, 680);
        auto *otherTools = PanelStyle::adaptiveRow(*home, 510);
        auto tile = [&](Glyph glyph, const QString &name, const QString &detail, std::function<void()> action,
                        int shortcut = 0) {
            const QString key = shortcut == 1 ? "Ctrl + Alt + A" : shortcut == 2 ? "Ctrl + Alt + R" : "";
            auto *b = PanelStyle::toolCard(glyph, name, detail, shortcut != 0, key);
            if (shortcut)
                shortcutTiles.insert(shortcut, b);
            connect(b, &QPushButton::clicked, this, [this, action] { guard(action); });
            return b;
        };
        primaryTools->addWidget(
            tile(Glyph::Screenshot, "区域截图", "框选、标注与复制", [this] { capture(false, false); }, 1), 1);
        startArea = tile(Glyph::Video, "区域录制", "录制选区画面与声音", [this] { capture(true, false); }, 2);
        primaryTools->addWidget(startArea, 1);
        otherTools->addWidget(tile(Glyph::Fullscreen, "全屏截图", "截取所有屏幕", [this] { capture(false, true); }), 1);
        otherTools->addWidget(tile(Glyph::LongShot, "长截图", "滚动拼接长图", [this] { capture(false, false, true); }), 1);
        startFull = tile(Glyph::EntireRecord, "全屏录制", "录制整个桌面", [this] { capture(true, true); });
        otherTools->addWidget(startFull, 1);

        home->addSpacing(PanelStyle::textGap);
        auto *details = PanelStyle::adaptiveRow(*home, 650);
        auto *video = card(details);
        video->addWidget(text("录制设置", "cardName"));
        auto *format = row(video);
        auto *labels = new QVBoxLayout;
        labels->setSpacing(PanelStyle::textGap);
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
        folderMark->setFixedSize(20, 20);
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
        home->addStretch();

        auto *healthLayout = page("健康助手");
        auto *outer = PanelStyle::adaptiveRow(*healthLayout, 650);
        auto *filter = card(outer);
        toggleRow(filter, "防蓝光模式", blue);

        filter->addSpacing(PanelStyle::textGap);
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
            bar.addPixmap(stripe(PanelStyle::tokens().meterInactive), QIcon::Normal, QIcon::Off);
            bar.addPixmap(stripe(PanelStyle::tokens().meterActive), QIcon::Normal, QIcon::On);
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
        doc->addWidget(docSample);
        doc->addStretch();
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
            [this, titleBar, folderMark] {
                captureBanner->refreshTheme(height() < 580);
                setStyleSheet(PanelStyle::stylesheet());
                PanelStyle::styleMenu(trayMenu);
                const QColor normal = PanelStyle::tokens().iconInk;
                folderMark->setPixmap(PanelStyle::icon(Glyph::Folder, false, normal)
                                          .pixmap(QSize(20, 20), folderMark->devicePixelRatioF()));
                for (auto *b : navigation->buttons())
                    static_cast<NavigationButton *>(b)->refreshIcon();
                for (auto *a : trayMenu.actions())
                    if (a->property("deskGlyph").isValid())
                        a->setIcon(PanelStyle::icon(Glyph(a->property("deskGlyph").toInt()), false, normal));
                titleBar->refreshIcons();
                notifications.refreshTheme();
                hud.refreshTheme();
                if (toolbox)
                    toolbox->refreshTheme();
                update();
            },
            [this] {
                for (int i : {SettingsPage::CaptureShortcut, SettingsPage::RecordShortcut})
                {
                    auto *tile = shortcutTiles.value(i);
                    auto *cap = tile->findChild<QLabel *>("keycap");
                    const QString key = preferences->shortcutText(i);
                    cap->setText(key);
                    cap->setVisible(!key.isEmpty());
                }
            },
            [this] { return rec.busy() || hud.preparing() || selecting; },
            [this](QString msg) { say(msg); });
        healthLayout->addStretch();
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
        toolbox = new Toolbox(page("工具箱"), cfg, notifications, this,
                              [this](Toolbox::Tool tool) { runToolbox(tool); });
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
        settingsLayout->addStretch();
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
        go(CaptureTools);
        setupTray(openFolderShortcut);
        connectRecordingControls();
        statusText = "等待录制";
        recordingUI();
        guard([this] {
            auto e = eyes.reset();
            if (!e.isEmpty())
                say(e);
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
            toolbox->releasePins();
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
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (captureBanner && (event->oldSize().height() < 580) != (height() < 580))
            captureBanner->refreshTheme(height() < 580);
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
                    switch (id)
                    {
                    case SettingsPage::CaptureShortcut:
                        capture(false, false);
                        break;
                    case SettingsPage::RecordShortcut:
                        if (hud.preparing())
                            hud.cancelPreparation();
                        else if (rec.busy())
                            rec.stop();
                        else
                            capture(true, false);
                        break;
                    case SettingsPage::PinShortcut:
                        runToolbox(Toolbox::Tool::PinWindow);
                        break;
                    case SettingsPage::ColorShortcut:
                        runToolbox(Toolbox::Tool::PickColor);
                        break;
                    }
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
                if (toolbox)
                    toolbox->cancelSelection();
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
                {
                    if (toolbox)
                        toolbox->cancelSelection();
                    eyeRecovery.stop();
                }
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
} // namespace

int runMainWindow(QApplication &app, bool startup)
{
    const PanelStyle::ThemeTokens &t = PanelStyle::tokens();
    QPalette palette = app.style()->standardPalette();
    palette.setColor(QPalette::Window, t.window);
    palette.setColor(QPalette::WindowText, t.text);
    palette.setColor(QPalette::Base, t.base);
    palette.setColor(QPalette::Text, t.text);
    palette.setColor(QPalette::Highlight, t.highlight);
    app.setPalette(palette);
    Panel panel;
    if (!startup || !QSystemTrayIcon::isSystemTrayAvailable())
        panel.show();
    QTimer::singleShot(0, &panel, &ReleasePage::acknowledgeStartup);
    return app.exec();
}
