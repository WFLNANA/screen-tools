#include "mainwindow.h"
#include "quickpanel.h"
#include "skyline.h"
#include "toolbox.h"
#include "capture/capture.h"
#include "capture/recordingregion.h"
#include "capture/timedscreenshot.h"
#include "display/eyes.h"
#include "memo/memopage.h"
#include "settings/updates.h"
#include "recording/recordhud.h"
#include "recording/recordresolution.h"
#include "recording/worker.h"
#include "settings/settingspage.h"
#include "system/systeminfopage.h"
#include "system/taskbarmetrics.h"
#include "ui/notification.h"
#include "ui/panelstyle.h"
#include "ui/actionscene.h"
#include "ui/glass.h"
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

constexpr char fullScreenshotModeKey[] = "capture/fullScreenMode";
constexpr char fullRecordingModeKey[] = "record/fullScreenMode";
constexpr char singleScreenMode[] = "single";
constexpr char multiScreenMode[] = "multi";

class HoverTipFilter final : public QObject
{
  public:
    using QObject::QObject;
    bool eventFilter(QObject *widget, QEvent *event) override
    {
        return event->type() == QEvent::ToolTip && !widget->property("deskAllowTooltip").toBool();
    }
};

class HealthBanner final : public QWidget
{
  public:
    HealthBanner() { setFixedHeight(108); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath clip;
        clip.addRoundedRect(rect(),PanelStyle::tokens().radiusCard,PanelStyle::tokens().radiusCard);
        p.setClipPath(clip);
        PanelStyle::paintGlassScene(p, rect(), Glyph::Eye, true);
        QLinearGradient mist(0,0,qMax(360,width()*2/3),0);
        const auto tint = PanelStyle::darkTheme() ? PanelStyle::tokens().surface : QColor("#dff3ed");
        mist.setColorAt(0,tint);
        mist.setColorAt(.45,tint);
        mist.setColorAt(1,Qt::transparent);
        p.fillRect(rect(),mist);
    }
};

class DocumentPreview final : public QWidget
{
    bool green = false;

  public:
    DocumentPreview()
    {
        setAccessibleName("文档底色预览");
        setFixedHeight(54);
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
        p.setBrush(green ? QColor("#cce8cf") : t.alternateBase);
        p.drawRoundedRect(QRectF(rect()),10,10);
        p.setPen(green ? QColor("#344658") : t.text);
        QFont sample("Georgia");
        sample.setPixelSize(28);
        p.setFont(sample);
        p.drawText(QRect(18,0,50,height()),Qt::AlignVCenter,"Aa");
        p.setFont(font());
        p.drawText(rect().adjusted(80,0,-8,0),Qt::AlignVCenter,green ? "文档底色预览 · 豆沙绿" : "文档底色预览 · 系统原色");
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
        const QColor normal = PanelStyle::tokens().railInk;
        const QColor accent = PanelStyle::tokens().accentInk;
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
        if (option.state.testFlag(QStyle::State_HasFocus))
        {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(isChecked() ? PanelStyle::tokens().accentInk : PanelStyle::tokens().railInk, 1.5));
            painter.drawRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), 6, 6);
        }
    }
};

class Panel final : public QWidget
{
    enum Page
    {
        Screenshots,
        Recording,
        Health,
        Settings,
        SystemInfo,
        ToolboxTools,
        PersonalMemo,
        SkylineSettings
    };

    struct RecordingPlan
    {
        RecordingOptions options;
        QRect area;
        QRegion regionDisplays;
        QList<DesktopDisplay> fullScreenDisplays;
        QString resolution, directory;
    };

    RecordingClient rec;
    RecordHud hud;
    TimedScreenshot timedScreenshot{*this};
    std::optional<RecordingPlan> recordingPlan;
    QList<DesktopDisplay> activeRecordingDisplays;
    bool scheduledSession = false;
    Eyes eyes;
    QSettings cfg;
    Skyline skyline{cfg};
    std::function<void()> createSkylineSettings;
    QSystemTrayIcon tray;
    QMenu trayMenu;
    QMenu *quickTray = nullptr;
    TaskbarMetrics taskbarMetrics;
    QuickPanel *workspace = nullptr;
    DisplayPreview *displayPreview = nullptr;
    QStackedWidget *tabs = new QStackedWidget;
    QLabel *pageTitle = new QLabel;
    QFrame *brand = new QFrame, *side = new QFrame;
    QVBoxLayout *nav = nullptr;
    QList<QLabel *> groupLabels;
    QButtonGroup *navigation = new QButtonGroup(this);
    QLabel *recordState = new QLabel, *recordClock = new QLabel;
    QLabel *timedState = nullptr;
    QPushButton *cancelTimed = nullptr, *openTimedFolder = nullptr;
    QString timedResult, timedDirectory;
    Notification notifications;
    QList<PanelStyle::FolderLabel *> outputLabels;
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
    Toolbox *toolbox = nullptr;
    MemoPage *memo = nullptr;
    QHash<int, QPushButton *> shortcutTiles;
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
    QVBoxLayout *page(QString name, bool workspace = false)
    {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *body = new QWidget;
        body->setProperty("deskWorkspace", workspace);
        scroll->setWidget(body);
        body->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        auto *l = new QVBoxLayout(body);
        constexpr int inset = PanelStyle::workspaceInset;
        l->setContentsMargins(inset, 0, inset, inset);
        l->setSpacing(PanelStyle::cardInset);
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
        l->setContentsMargins(20, 18, 20, 18);
        l->setSpacing(PanelStyle::controlGap);
        return l;
    }
    static QFormLayout *workspaceForm(QVBoxLayout &parent)
    {
        auto *form = new QFormLayout;
        form->setContentsMargins(0, 0, 0, 0);
        form->setHorizontalSpacing(PanelStyle::cardGap);
        form->setVerticalSpacing(12);
        form->setLabelAlignment(Qt::AlignLeft);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        parent.addLayout(form);
        return form;
    }
    void go(Page index)
    {
        if (index == SkylineSettings && createSkylineSettings)
        {
            createSkylineSettings();
            createSkylineSettings = {};
        }
        if (workspace->isQuick())
            workspace->switchMode(false);
        cfg.setValue("ui/page", int(index));
        tabs->setCurrentIndex(index);
        if (auto *b = navigation->button(index))
        {
            b->setChecked(true);
            pageTitle->setText(b->text());
            auto *focused = qobject_cast<QAbstractButton *>(focusWidget());
            if (focused && focused != b && navigation->id(focused) >= 0)
                b->setFocus(Qt::OtherFocusReason);
        }
    }
    void toggleRow(QBoxLayout *box, QString name, Glyph glyph, QCheckBox *sw)
    {
        auto *r = PanelStyle::sectionHeading(name, glyph);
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
    void updateMemoCaptureState()
    {
        if (memo)
            memo->setCaptureActive(selecting || rec.busy() || hud.preparing() || timedScreenshot.busy());
    }
    void recordingUI()
    {
        const bool busy = rec.busy(), pending = recordingPlan.has_value();
        updateMemoCaptureState();
        if (quickTray)
        {
            QMenu *menu = busy || pending || timedScreenshot.busy() || hud.preparing() ? &trayMenu : quickTray;
            if (tray.contextMenu() != menu)
            {
                tray.contextMenu()->hide();
                tray.setContextMenu(menu);
            }
        }
        startArea->setEnabled(!busy && !pending && !timedScreenshot.busy());
        startFull->setEnabled(!busy && !pending && !timedScreenshot.busy());
        for (auto id : {QuickPanel::Area, QuickPanel::Entire, QuickPanel::Timed, QuickPanel::Long})
            workspace->actions[id]->setEnabled(!busy && !timedScreenshot.busy() && !hud.preparing());
        workspace->actions[QuickPanel::FullRecord]->setEnabled(startFull->isEnabled());
        workspace->actions[QuickPanel::Record]->setEnabled(!timedScreenshot.busy());
        workspace->actions[QuickPanel::Record]->setAccessibleName(
            busy ? "录制状态" : pending ? "录制计划" : "区域录制");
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
        const auto clock = rec.capturing() ? rec.timeText() : QString();
        hud.setRecordingTime(clock);
        recordClock->setText(clock.isEmpty() ? QStringLiteral("00:00:00") : clock);
        recordClock->setVisible(!pending && (!clock.isEmpty() || statusText.isEmpty()));
        recordState->setText(pending ? planSummary() : statusText.isEmpty() ? QStringLiteral("选择录制范围后，可预约开始时间和时长") : statusText);
    }
    QString planSummary() const
    {
        const auto &plan = *recordingPlan;
        const auto duration = plan.options.durationMs > 0
            ? QString("%1 分钟").arg(plan.options.durationMs / 60000) : QStringLiteral("不限时长");
        return QString("%1 开始 · %2 · %3").arg(plan.options.startAt.toLocalTime().toString("yyyy-MM-dd HH:mm"),
            plan.fullScreenDisplays.isEmpty() ? QStringLiteral("选区") : QStringLiteral("全屏"), duration);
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
    void startRecording(const RecordingPlan &plan)
    {
        memo->setCaptureActive(true);
        activeRecordingDisplays = plan.fullScreenDisplays;
        QList<QRect> masks;
        if (!activeRecordingDisplays.isEmpty())
            masks = displayMasks(plan.area, displayBounds(activeRecordingDisplays));
        rec.start(plan.area, plan.options.speaker, plan.options.microphone, plan.directory, plan.resolution,
                  plan.options.durationMs, masks);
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

        const auto displays = desktopDisplays();
        const auto &pending = *recordingPlan;
        bool layoutMatches = selectedDisplaysAvailable(pending.fullScreenDisplays, displays);
        if (pending.fullScreenDisplays.isEmpty())
        {
            QRegion visibleRegion;
            for (const auto &display : displays)
                visibleRegion += pending.area.intersected(display.bounds);
            layoutMatches = !visibleRegion.isEmpty() && visibleRegion == pending.regionDisplays;
        }
        if (!layoutMatches)
        {
            clearRecordingPlan("计划未执行，显示器布局已变化。", true);
            return;
        }
        timedScreenshot.cancel("定时截图已停止，开始计划录屏");
        auto plan = std::move(*recordingPlan);
        recordingPlan.reset();
        scheduledSession = true;
        const auto handle = reinterpret_cast<HWND>(winId());
        if (!SetWindowDisplayAffinity(handle, 0x11) || QOperatingSystemVersion::current().microVersion() < 19041)
            hide();
        hud.beginScheduled(plan.area, plan.options, displayBounds(plan.fullScreenDisplays));
        startRecording(plan);
    }
    void submitRecording(RecordingPlan plan, bool reopen)
    {
        if (!plan.fullScreenDisplays.isEmpty() &&
            !selectedDisplaysAvailable(plan.fullScreenDisplays, desktopDisplays()))
        {
            hud.finish();
            recordingUI();
            if (reopen)
                showPanel();
            say("显示器布局已变化，请重新发起全屏录制。", Notification::Tone::Warning);
            return;
        }
        speaker->setChecked(plan.options.speaker);
        mic->setChecked(plan.options.microphone);
        cfg.sync();
        if (plan.options.startAt.isValid())
        {
            recordingPlan = std::move(plan);
            go(Recording);
            recordingUI();
            tray.showMessage("已安排定时录屏", planSummary());
            if (reopen)
                showPanel();
        }
        else
            guard([this, &plan] { startRecording(plan); });
    }
    void runToolbox(Toolbox::Tool tool)
    {
        if (selecting || sessionLocked || suspended || quitting || QApplication::activeModalWidget())
            return;
        if (rec.busy() || hud.preparing() || timedScreenshot.busy())
        {
            say("请先结束当前截图或录制任务。", Notification::Tone::Warning);
            return;
        }
        skyline.dismiss();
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

    QList<DesktopDisplay> selectFullScreenDisplays(bool record, std::optional<QPoint> pointer)
    {
        const auto displays = desktopDisplays();
        if (displays.isEmpty())
        {
            say("未找到可用的显示器。", Notification::Tone::Warning);
            return {};
        }
        const auto key = record ? fullRecordingModeKey : fullScreenshotModeKey;
        const bool multi = cfg.value(key).toString() == QLatin1StringView(multiScreenMode);
        auto selected = defaultCaptureDisplays(displays, pointer, multi);
        if (multi && !record)
        {
            const auto chosen = displayPreview->selection(displays);
            if (!chosen.isEmpty())
                return chosen;
        }
        if (multi && displays.size() > 2)
            return chooseCaptureDisplays(displays, selected,
                record ? QStringLiteral("选择录制的显示器") : QStringLiteral("选择截图的显示器"), this);
        return selected;
    }
    void prepareFullScreenRecording(const QList<DesktopDisplay> &selected, bool reopen)
    {
        const auto bounds = displayBounds(selected);
        QRect area;
        for (const auto &boundsForDisplay : bounds)
            area = area.united(boundsForDisplay);
        const auto preset = resolution->currentData().toString();
        hud.prepare(area, speaker->isChecked(), mic->isChecked(),
                    [this, area, preset, selected, reopen](RecordingOptions options) {
                        submitRecording({options, area, {}, selected, preset, output}, reopen);
                    },
                    [this, reopen] {
                        recordingUI();
                        if (reopen)
                            showPanel();
                    }, recordResolution(preset).encodedSize(area.size()), bounds);
        recordingUI();
    }
    void refreshTimedScreenshot()
    {
        const bool busy = timedScreenshot.busy();
        const auto status = timedScreenshot.status();
        timedState->setText(busy ? status : timedResult);
        timedState->setVisible(busy || !timedResult.isEmpty());
        cancelTimed->setVisible(busy);
        openTimedFolder->setVisible(!busy && !timedDirectory.isEmpty());
        timedState->parentWidget()->setVisible(busy || !timedResult.isEmpty() || !timedDirectory.isEmpty());
        tray.setToolTip(busy ? QStringLiteral("简助手\n") + status : QStringLiteral("简助手"));
        recordingUI();
    }
    void captureAfterDelay(const QRect &area, const QList<DesktopDisplay> &displays, bool reopen)
    {
        if (quitting || sessionLocked || suspended)
            return;
        selecting = true;
        updateMemoCaptureState();
        const bool restorePanel = reopen || (isVisible() && !isMinimized());
        notifications.dismiss();
        hide();
        const auto restore = qScopeGuard([this, restorePanel] {
            selecting = false;
            updateMemoCaptureState();
            if (restorePanel && !quitting && !sessionLocked && !suspended)
                showPanel();
        });
        DwmFlush();
        const auto frame = freezeDesktop(displays);
        captureScreenshot(frame, output, false, false, {}, area);
    }
    bool startTimedScreenshot(const DesktopFrame &frame, const TimedScreenshotSelection &selection, bool reopen)
    {
        if (quitting || sessionLocked || suspended)
            return false;
        QList<DesktopDisplay> selected;
        QList<MonitorTile> monitors;
        for (const auto &tile : frame.monitors)
        {
            if (!tile.physical.intersects(selection.area))
                continue;
            const auto display = desktopDisplayFor(*tile.screen);
            if (!display || display->bounds != tile.physical)
            {
                say("所选显示器布局已变化，请重新框选。", Notification::Tone::Warning);
                return false;
            }
            selected.append(*display);
            monitors.append(tile);
        }
        if (selected.isEmpty())
        {
            say("未找到可截图的选区，请重新框选。", Notification::Tone::Warning);
            return false;
        }
        timedResult.clear();
        timedDirectory.clear();
        if (selection.options.mode == TimedScreenshotOptions::Burst)
            timedScreenshot.startBurst(selection.area, std::move(selected), output, selection.options);
        else
            timedScreenshot.startDelay(selection.area, monitors, selection.options.delaySeconds,
                [this, area = selection.area, selected, reopen] {
                    guard([&] { captureAfterDelay(area, selected, reopen); });
                });
        return true;
    }
    void capture(bool record, bool full, bool scrolling = false, CaptureStart start = CaptureStart::Edit)
    {
        if (selecting || rec.busy() || timedScreenshot.busy())
            return;
        if (record && recordingPlan)
        {
            go(Recording);
            showPanel();
            return;
        }
        skyline.dismiss();
        if (!memo->allowCapture())
            return;
        POINT cursor;
        std::optional<QPoint> pointer;
        if (full && GetCursorPos(&cursor))
            pointer.emplace(cursor.x, cursor.y);
        selecting = true;
        updateMemoCaptureState();
        auto clear = qScopeGuard([this] {
            selecting = false;
            updateMemoCaptureState();
        });
        notifications.dismiss();
        hud.cancelPreparation();
        const bool reopen = isVisible();
        bool startedTimed = false;
        hide();
        auto restore = qScopeGuard([this, reopen, &startedTimed] {
            if (reopen && !startedTimed && !rec.busy() && !hud.preparing() && !quitting && !sessionLocked && !suspended)
                showPanel();
        });
        const auto selected = full ? selectFullScreenDisplays(record, pointer) : QList<DesktopDisplay>{};
        if (full && selected.isEmpty())
            return;
        QApplication::processEvents();
        if (quitting || sessionLocked || suspended)
            return;
        DwmFlush();
        if (record && full)
        {
            prepareFullScreenRecording(selected, reopen);
            return;
        }
        const DesktopFrame frame = freezeDesktop(selected);
        if (!record)
        {
            const auto options = timedScreenshotDefaults(cfg);
            const auto timed = captureScreenshot(frame, output, full, scrolling, {}, {}, options, start);
            if (timed)
                startedTimed = startTimedScreenshot(frame, *timed, reopen);
            return;
        }
        const QString preset = resolution->currentData().toString();
        const auto region = prepareRecordingRegion(frame, hud, speaker->isChecked(), mic->isChecked(), preset);
        if (region)
        {
            QRegion regionDisplays;
            for (const auto &monitor : frame.monitors)
                regionDisplays += region->area.intersected(monitor.physical);
            submitRecording({region->options, region->area, regionDisplays, {}, preset, output}, reopen);
        }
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
        bool fullscreen = (blue->isChecked() || green->isChecked()) && fullPause->isChecked() && fullscreenOther();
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
        cfg.setValue("eyes/blue", blue->isChecked());
        cfg.setValue("eyes/green", green->isChecked());
        cfg.sync();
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
        memo->lock();
        timedScreenshot.cancel();
        toolbox->releasePins();
        qApp->quit();
    }

    void setupSkyline()
    {
        skyline.blocked = [this] {
            return quitting || sessionLocked || suspended || selecting || rec.busy() || hud.preparing() ||
                   timedScreenshot.busy();
        };
        skyline.triggered = [this](Skyline::Action action) {
            using A = Skyline::Action;
            guard([this, action] {
                switch (action)
                {
                case A::Area: return capture(false, false);
                case A::Full: return capture(false, true);
                case A::Long: return capture(false, false, true);
                case A::Record: return capture(true, false);
                case A::Timed: return capture(false, false, false, CaptureStart::Timing);
                case A::Extract: return capture(false, false, false, CaptureStart::ExtractText);
                case A::Color: return runToolbox(Toolbox::Tool::PickColor);
                case A::Pin: return runToolbox(Toolbox::Tool::PinWindow);
                case A::Folder: return openOutputDirectory();
                case A::Panel: workspace->switchMode(false); break;
                case A::Memo: go(PersonalMemo); break;
                case A::Alarm: go(ToolboxTools); break;
                case A::Health: go(Health); break;
                case A::System: go(navigation->button(SystemInfo)->isHidden() ? Settings : SystemInfo); break;
                case A::More:
                case A::Count: return;
                }
                showPanel();
            });
        };
        skyline.openSettings = [this] {
            go(SkylineSettings);
            showPanel();
        };
        skyline.setRunning(skyline.options().enabled);
    }

    void setupTray(const std::function<void()> &openFolderShortcut)
    {
        trayMenu.setObjectName("trayMenu");
        PanelStyle::styleMenu(trayMenu);
        quickTray = workspace->trayLauncher([this]{ showPanel(); }, [this]{ requestExit(); });
        connect(quickTray, &QMenu::aboutToHide, this, [this] {
            if (!isVisible())
                PanelStyle::releaseLandscapes();
        });
        tray.setContextMenu(quickTray);
        auto trayAction = [this](Glyph glyph, const QString &title, auto *target, auto handler) {
            const QColor normal(PanelStyle::tokens().iconInk);
            auto *action = trayMenu.addAction(PanelStyle::icon(glyph, false, normal), title, target, handler);
            action->setProperty("deskGlyph", int(glyph));
            return action;
        };
        trayAction(Glyph::Screenshot, "打开截图", this, [this] {
            go(Screenshots);
            showPanel();
        });
        trayAction(Glyph::Video, "打开录屏", this, [this] {
            go(Recording);
            showPanel();
        });
        trayMenu.addSeparator();
        auto *shotAction =
            trayAction(Glyph::Screenshot, "区域截图", this, [this] { guard([this] { capture(false, false); }); });
        auto *timedAction = trayAction(Glyph::Alarm, "定时截图", this, [this] {
            QTimer::singleShot(0, this, [this] { guard([this] { capture(false, false, false, CaptureStart::Timing); }); });
        });
        auto *timedInfo = trayMenu.addAction(QString());
        timedInfo->setEnabled(false);
        auto *cancelTimedAction = trayAction(Glyph::Close, "取消定时截图", this, [this] { timedScreenshot.cancel(); });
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
        trayAction(Glyph::Memo, "备忘录", this, [this] {
            go(PersonalMemo);
            showPanel();
        });
        auto *pinAction = trayAction(Glyph::Pin, "置顶其它应用", this, [this] {
            QTimer::singleShot(0, this, [this] { runToolbox(Toolbox::Tool::PinWindow); });
        });
        auto *colorAction = trayAction(Glyph::Pipette, "颜色拾取", this, [this] {
            QTimer::singleShot(0, this, [this] { runToolbox(Toolbox::Tool::PickColor); });
        });
        trayMenu.addSeparator();
        trayAction(Glyph::Folder, "打开保存目录", this, openFolderShortcut);
        trayAction(Glyph::Settings, "设置", this, [this] {
            go(Settings);
            showPanel();
        });
        trayAction(Glyph::Exit, "退出", this, [this] { requestExit(); });
        connect(&trayMenu, &QMenu::aboutToShow, this,
                [this, shotAction, timedAction, timedInfo, cancelTimedAction, recordAction, fullRecordAction,
                 cancelRecordAction, planInfo, cancelPlanAction, pinAction, colorAction] {
            const bool busy = rec.busy(), preparing = hud.preparing(), timing = timedScreenshot.busy();
            const bool available = !busy && !selecting && !timing;
            const bool pending = recordingPlan.has_value();
            shotAction->setEnabled(available);
            timedAction->setEnabled(available && !preparing);
            timedInfo->setText(timedScreenshot.status());
            timedInfo->setVisible(timing);
            cancelTimedAction->setVisible(timing);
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
                    go(Recording);
                else if (timedScreenshot.busy())
                    go(Screenshots);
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
            activeRecordingDisplays.clear();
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
                go(Recording);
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
        constexpr int margin = PanelStyle::panelShadowMargin;
        PanelStyle::roundWindow(*this, 19);
        setMinimumSize(620 + 2 * margin, 440 + 2 * margin);
        const QSize preferred(1060 + 2 * margin, 684 + 2 * margin);
        resize(preferred.boundedTo(screen()->availableGeometry().size()));
        const auto movies = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
        output = cfg.value("output", movies + "/简助手").toString();
        auto *shell = new QVBoxLayout(this);
        shell->setContentsMargins(margin, margin, margin, margin);
        shell->setSpacing(0);
        const auto openFolderShortcut = [this] { guard([this] { openOutputDirectory(); }); };
        const auto lockScreen = [this] {
            if (!LockWorkStation())
                PanelStyle::information(this, "锁屏", "Windows 无法启动锁屏，请稍后重试。", QMessageBox::Warning);
        };
        auto *titleBar = new PanelStyle::TitleBar(this, lockScreen, openFolderShortcut);
        workspace = new QuickPanel(this, titleBar);
        shell->addWidget(workspace);
        workspace->switchMode = [this](bool quick) {
            workspace->setQuick(quick);
            cfg.setValue("ui/quick", quick);
        };
        titleBar->setFixedHeight(76);
        brand->setObjectName("brand");
        brand->setFixedWidth(170);
        brand->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *brandRow = new QHBoxLayout(brand);
        brandRow->setContentsMargins(24, 0, 0, 0);
        brandRow->setSpacing(10);
        auto *logo = new QLabel;
        logo->setObjectName("appLogo");
        logo->setPixmap(windowIcon().pixmap(QSize(30, 30), devicePixelRatioF()));
        brandRow->addWidget(logo);
        brandRow->addWidget(text(windowTitle(), "appTitle"));
        brandRow->addStretch();
        auto *titleRow = static_cast<QHBoxLayout *>(titleBar->layout());
        titleRow->setContentsMargins(0, 0, 18, 0);
        titleRow->setSpacing(4);
        titleRow->insertWidget(0, brand);
        pageTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
        pageTitle->setObjectName("pageTitle");
        pageTitle->setContentsMargins(PanelStyle::workspaceInset - titleRow->spacing(), 0, 0, 0);
        titleRow->insertWidget(1, pageTitle);
        auto *updateButton = new QToolButton(titleBar);
        updateButton->setObjectName("updateShortcut");
        updateButton->setProperty("deskGlyph", int(Glyph::Refresh));
        updateButton->setProperty("deskAllowTooltip", true);
        updateButton->setIconSize({18, 18});
        updateButton->setMinimumWidth(34);
        updateButton->setFixedHeight(26);
        updateButton->setFocusPolicy(Qt::StrongFocus);
        updateButton->setCursor(Qt::PointingHandCursor);
        updateButton->hide();
        titleBar->actions->setContentsMargins(0, 0, 0, 0);
        titleBar->actions->insertWidget(0, updateButton);
        titleRow->setAlignment(titleBar->actions, Qt::AlignVCenter);
        notifications.attachTo(*titleBar);

        auto *content = workspace->content();
        side->setObjectName("sidebar");
        side->setFixedWidth(170);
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
        nav = new QVBoxLayout(navBody);
        nav->setContentsMargins(12, 0, 12, 18);
        nav->setSpacing(4);
        auto navItem = [&](Page index, Glyph graphic, QString title) {
            auto *b = new NavigationButton(graphic);
            b->setFocusPolicy(Qt::StrongFocus);
            b->setObjectName("navItem");
            b->setIconSize({21, 21});
            b->setText(title);
            b->setAccessibleName(title);
            b->setCursor(Qt::PointingHandCursor);
            b->setCheckable(true);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            navigation->addButton(b, index);
            nav->addWidget(b);
        };
        auto group = [this](const QString &name) {
            auto *heading = text(name,"navGroup");
            groupLabels.append(heading);
            heading->setFixedHeight(24);
            nav->addWidget(heading);
        };
        group("屏幕操作");
        navItem(Screenshots, Glyph::Screenshot, "截图");
        navItem(Recording, Glyph::Video, "录屏");
        navItem(SkylineSettings, Glyph::Skyline, "晾衣绳");
        nav->addSpacing(12);
        group("日常工具");
        navItem(ToolboxTools, Glyph::Toolbox, "工具箱");
        navItem(PersonalMemo, Glyph::Memo, "备忘录");
        navItem(Health, Glyph::Eye, "健康助手");
        navItem(SystemInfo, Glyph::Activity, "系统信息");
        nav->addStretch();
        nav->addWidget(PanelStyle::sectionDivider());
        nav->addSpacing(6);
        navItem(Settings, Glyph::Settings, "设置");
        auto *body = new QFrame;
        body->setObjectName("panelBody");
        content->addWidget(body, 1);
        auto *root = new QVBoxLayout(body);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);
        root->addWidget(tabs, 1);
        connect(navigation, &QButtonGroup::idClicked, this, [this](int i) { go(static_cast<Page>(i)); });
        auto *screenshotPage = page("截图", true);
        auto *recordingPage = page("录屏", true);

        auto tile = [&](Glyph glyph, const QString &name, const QString &detail, std::function<void()> action,
                        int shortcut = 0) {
            const QString key = shortcut == 1 ? "Ctrl + Alt + A" : shortcut == 2 ? "Ctrl + Alt + R" : "";
            auto *b = PanelStyle::workspaceAction(glyph, name, detail, key);
            if (shortcut)
                shortcutTiles.insert(shortcut, b);
            connect(b, &QPushButton::clicked, this, [this, action] { guard(action); });
            return b;
        };
        constexpr int workspaceColumns = 580;
        auto *screenshotTools = PanelStyle::adaptiveRow(*screenshotPage, 642, PanelStyle::cardGap);
        screenshotTools->addWidget(
            tile(Glyph::Screenshot, "区域截图", "框选、标注或定时", [this] { capture(false, false); }, 1), 340);
        screenshotTools->addWidget(
            tile(Glyph::Fullscreen, "全屏截图", "截取显示器画面", [this] { capture(false, true); }), 239);
        screenshotTools->addWidget(
            tile(Glyph::LongShot, "长截图", "滚动拼接", [this] { capture(false, false, true); }), 239);

        auto *recordingTools = PanelStyle::adaptiveRow(*recordingPage, workspaceColumns, PanelStyle::cardGap);
        startArea = tile(Glyph::Video, "区域录制", "录制框选范围", [this] { capture(true, false); }, 2);
        startFull = tile(Glyph::EntireRecord, "全屏录制", "录制显示器画面", [this] { capture(true, true); });
        recordingTools->addWidget(startArea, 1);
        recordingTools->addWidget(startFull, 1);

        auto addFullScreenScope = [this](QFormLayout &form, const QString &labelText, const char *key,
                                        const QString &accessibleName) {
            auto *scope = PanelStyle::choiceBox();
            scope->setAccessibleName(accessibleName);
            scope->setAccessibleDescription("单屏使用鼠标所在的显示器。多屏时，两块屏幕默认全选，三块及以上可选择。");
            scope->addItem("鼠标所在屏幕", QString::fromLatin1(singleScreenMode));
            scope->addItem("多个屏幕", QString::fromLatin1(multiScreenMode));
            scope->setCurrentIndex(qMax(0, scope->findData(cfg.value(key))));
            connect(scope, &QComboBox::currentIndexChanged, this, [this, scope, key] {
                cfg.setValue(key, scope->currentData());
            });
            PanelStyle::addWorkspaceField(form, labelText, *scope);
        };
        auto *screenshotSettings = PanelStyle::adaptiveRow(*screenshotPage, workspaceColumns, 16);
        auto *screenSettings = PanelStyle::workspaceSurface(*screenshotSettings, 348);
        screenSettings->parentWidget()->setMinimumHeight(250);
        screenSettings->addLayout(PanelStyle::sectionHeading("全屏范围", Glyph::Device));
        auto *scope = PanelStyle::sectionTabs();
        scope->setExpanding(true);
        scope->setAccessibleName("全屏截图范围");
        scope->addTab("鼠标所在屏幕");
        scope->addTab("多个屏幕");
        scope->setCurrentIndex(cfg.value(fullScreenshotModeKey).toString() == multiScreenMode ? 1 : 0);
        screenSettings->addWidget(scope);
        displayPreview = new DisplayPreview;
        displayPreview->setMulti(scope->currentIndex() == 1);
        screenSettings->addWidget(displayPreview);
        connect(scope,&QTabBar::currentChanged,this,[this](int index){
            cfg.setValue(fullScreenshotModeKey,index ? multiScreenMode : singleScreenMode);
            displayPreview->setMulti(index == 1);
        });
        auto *timing = PanelStyle::workspaceSurface(*screenshotSettings, 478);
        addTimedScreenshotDefaults(*timing, cfg);

        auto *timedResultPanel = new QWidget;
        screenshotPage->addWidget(timedResultPanel);
        auto *timedRow = new QHBoxLayout(timedResultPanel);
        timedRow->setContentsMargins(0, 0, 0, 0);
        timedRow->setSpacing(PanelStyle::controlGap);
        timedResultPanel->hide();
        timedState = text({});
        timedRow->addWidget(timedState, 1);
        cancelTimed = button(timedRow, "取消定时截图", [this] { timedScreenshot.cancel(); });
        openTimedFolder = button(timedRow, "打开本次目录", [this] {
            QDesktopServices::openUrl(QUrl::fromLocalFile(timedDirectory));
        });
        auto *recordingDetails = PanelStyle::adaptiveRow(*recordingPage, workspaceColumns, 16);
        auto *video = PanelStyle::workspaceSurface(*recordingDetails, 1);
        video->addLayout(PanelStyle::sectionHeading("录制设置", Glyph::Settings));
        video->parentWidget()->setMinimumHeight(250);
        auto *videoForm = workspaceForm(*video);
        resolution->setAccessibleName("录制分辨率");
        resolution->setProperty("deskAllowTooltip", true);
        for (const auto &option : recordResolutions)
            resolution->addItem(QString::fromUtf8(option.label), QString::fromLatin1(option.key));
        PanelStyle::addWorkspaceField(*videoForm, "分辨率", *resolution);
        const auto &saved = recordResolution(cfg.value("record/resolution").toString());
        resolution->setCurrentIndex(resolution->findData(QString::fromLatin1(saved.key)));
        auto describe = [this] {
            const auto bounds = recordResolution(resolution->currentData().toString()).limit;
            const auto hint = bounds.isEmpty() ? QStringLiteral("按录制区域的实际像素输出")
                : QStringLiteral("最高 %1 × %2，较小选区保留原尺寸").arg(bounds.width()).arg(bounds.height());
            resolution->setToolTip(hint);
            resolution->setAccessibleDescription(hint);
        };
        describe();
        connect(resolution, &QComboBox::currentIndexChanged, this, [this, describe] {
            cfg.setValue("record/resolution", resolution->currentData());
            describe();
        });
        addFullScreenScope(*videoForm, "全屏范围", fullRecordingModeKey, "全屏录制范围");
        video->addWidget(PanelStyle::sectionDivider());
        auto *audio = row(video);
        auto *speakerLabel = text(speaker->accessibleName(), "workspaceField");
        speakerLabel->setWordWrap(false);
        speakerLabel->setBuddy(speaker);
        audio->addWidget(speakerLabel);
        audio->addWidget(speaker);
        audio->addSpacing(PanelStyle::cardGap);
        auto *micLabel = text(mic->accessibleName(), "workspaceField");
        micLabel->setWordWrap(false);
        micLabel->setBuddy(mic);
        audio->addWidget(micLabel);
        audio->addWidget(mic);
        audio->addStretch();
        speaker->setChecked(cfg.value("speaker", true).toBool());
        mic->setChecked(cfg.value("mic", false).toBool());
        connect(speaker, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("speaker", x); });
        connect(mic, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("mic", x); });
        video->addStretch();

        auto *files = PanelStyle::workspaceSurface(*recordingDetails, 1);
        files->addLayout(PanelStyle::sectionHeading("录制状态", Glyph::Video));
        auto *status = new QFrame;
        status->setObjectName("recordStatusInset");
        auto *current = new QVBoxLayout(status);
        current->setContentsMargins(0, 4, 0, 4);
        current->setSpacing(8);
        status->setMinimumHeight(108);
        recordState->setWordWrap(true);
        recordState->setTextFormat(Qt::PlainText);
        recordState->setAlignment(Qt::AlignCenter);
        recordState->setObjectName("muted");
        recordClock->setObjectName("recordClock");
        recordClock->setAlignment(Qt::AlignCenter);
        current->addWidget(recordClock);
        current->addWidget(recordState);
        files->addWidget(status);

        auto *recordControls = row(files);
        pauseRecording = button(recordControls, "暂停录制", [this] { rec.setPaused(!rec.paused()); });
        stop = button(recordControls, "停止并保存", [this] { rec.stop(); });
        stop->setProperty("destructive", true);
        cancelPlanButton = button(recordControls, "取消计划", [this] { clearRecordingPlan("已取消录屏计划"); });
        recordControls->addStretch();

        auto *actions = row(files);
        openLast = button(actions, "播放上次录像", [this] { playRecording(last); });
        openLast->setIcon(PanelStyle::icon(Glyph::Play));
        last = cfg.value("last").toString();
        openLast->setEnabled(QFileInfo(last).isFile());
        button(actions, "恢复中断录像", [this] { recover(); });
        actions->setStretch(0,1);
        actions->setStretch(1,1);
        files->addStretch();

        QList<QLabel *> folderMarks;
        for (auto *capturePage : {screenshotPage, recordingPage})
        {
            auto *location = PanelStyle::workspaceSurface(*capturePage);
            location->parentWidget()->setMinimumHeight(78);
            auto *path = row(location);
            auto *folderMark = new QLabel;
            folderMark->setFixedSize(20, 20);
            folderMarks.append(folderMark);
            path->addWidget(folderMark);
            path->addWidget(text("保存位置", "workspaceField"));
            auto *where = new PanelStyle::FolderLabel;
            outputLabels.append(where);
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
                    workspace->setFolder(dir);
                    cfg.setValue("output", dir);
                    for (auto *label : outputLabels)
                        label->setPath(dir);
                }
            });
        }

        screenshotPage->addStretch();
        recordingPage->addStretch();

        auto *healthLayout = page("健康助手");
        auto *filter = card(healthLayout);
        filter->setContentsMargins(0,0,0,16);
        auto *banner = new HealthBanner;
        filter->addWidget(banner);
        auto *headline = new QVBoxLayout(banner);
        headline->setContentsMargins(20,20,20,20);
        auto *blueRow = row(headline);
        blueRow->addWidget(text("防蓝光模式","featureName"));
        blueRow->addSpacing(16);
        blueRow->addWidget(blue);
        blueRow->addStretch();
        blue->setChecked(cfg.value("eyes/blue",false).toBool());
        auto *schedule = text({},"muted");
        headline->addWidget(schedule);
        auto *sr = row(filter);
        sr->setContentsMargins(20,0,20,0);
        sr->setSpacing(8);
        sr->addWidget(text("强度","workspaceField"));
        strength = qBound(1, cfg.value("strength", 3).toInt(), 5);
        for (int i = 1; i <= 5; i++)
        {
            auto *b = new QToolButton;
            b->setObjectName("level");
            b->setAccessibleName(QString("强度 %1 档").arg(i));
            b->setCheckable(true);
            b->setText(QString("%1 档").arg(i));
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            b->setIconSize({18, 12});
            b->setMinimumHeight(36);
            auto stripe = [](QColor c) {
                QPixmap pix(32, 32);
                pix.fill(Qt::transparent);
                QPainter p(&pix);
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                p.drawEllipse(pix.rect().adjusted(1,1,-1,-1));
                return pix;
            };
            QIcon bar;
            const QColor warmth = QColor::fromHsl(51 - 5 * i, 175 + 10 * i, 219 - 13 * i);
            bar.addPixmap(stripe(warmth), QIcon::Normal, QIcon::Off);
            bar.addPixmap(stripe(warmth), QIcon::Normal, QIcon::On);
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
        auto *scheduleRow = PanelStyle::adaptiveRow(*filter,640);
        scheduleRow->setContentsMargins(20,0,20,0);
        scheduleRow->addWidget(text("开启时段","workspaceField"));
        mode->addItems({"全天开启", "自定义时段"});
        mode->setAccessibleName("开启模式");
        mode->setCurrentIndex(cfg.value("schedule", false).toBool() ? 1 : 0);
        scheduleRow->addWidget(mode,1);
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
        scheduleRow->addWidget(timeRow,1);
        timeRow->setVisible(mode->currentIndex()==1);
        auto updateSchedule = [this,schedule] {
            schedule->setText(!blue->isChecked() ? QStringLiteral("当前未开启") :
                mode->currentIndex()==0 ? QStringLiteral("全天开启") :
                QString("每天  %1 – %2  自动开启").arg(from->text(),until->text()));
        };
        connect(blue,&QCheckBox::toggled,this,updateSchedule);
        connect(mode,&QComboBox::currentIndexChanged,this,updateSchedule);
        for (auto *edit : {from,until})
            connect(edit,&QTimeEdit::timeChanged,this,updateSchedule);
        updateSchedule();
        auto *eyeActions = new QHBoxLayout;
        scheduleRow->addLayout(eyeActions);
        button(eyeActions, "恢复原色", [this] { restoreEyes(); });
        button(eyeActions, "系统夜间模式", [] { QDesktopServices::openUrl(QUrl("ms-settings:nightlight")); });
        auto *outer = PanelStyle::adaptiveRow(*healthLayout,630,16);
        auto *doc = card(outer);
        toggleRow(doc, "豆沙绿护眼", Glyph::Eye, green);
        green->setChecked(cfg.value("eyes/green", false).toBool());
        doc->addWidget(docSample);
        auto *pauseCard = card(outer);
        toggleRow(pauseCard, "全屏暂停护眼", Glyph::Fullscreen, fullPause);
        fullPause->setChecked(cfg.value("fullPause", false).toBool());
        pauseCard->addWidget(text("进入全屏时暂停护眼，退出全屏后自动恢复。"));
        outer->setStretch(0, 1);
        outer->setStretch(1, 1);
        connect(blue, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled)
                eyes.allowGammaRetry();
            guard([this] { applyEyes(true); });
            cfg.setValue("eyes/blue", blue->isChecked());
            cfg.sync();
        });
        connect(green, &QCheckBox::toggled, this, [this] {
            guard([this] { applyEyes(false); });
            cfg.setValue("eyes/green", green->isChecked());
            cfg.sync();
        });
        connect(fullPause, &QCheckBox::toggled, this, [this](bool b) {
            cfg.setValue("fullPause", b);
            guard([this] { applyEyes(false); });
        });
        connect(mode, &QComboBox::currentIndexChanged, this, [this] { guard([this] { saveSchedule(); }); });
        for (auto *w : {from, until})
            connect(w, &QTimeEdit::timeChanged, this, [this] { guard([this] { saveSchedule(); }); });
        auto *settingsLayout = page("设置");
        tabs->widget(Settings)->setObjectName("settingsScroll");
        auto refreshSurfaces = [this] {
            setStyleSheet(PanelStyle::stylesheet());
            update();
        };
        preferences = new SettingsPage(
            settingsLayout, healthLayout, cfg, winId(), this,
            [this, titleBar, folderMarks, refreshSurfaces] {
                refreshSurfaces();
                PanelStyle::styleMenu(trayMenu);
                if (quickTray)
                {
                    PanelStyle::styleMenu(*quickTray);
                    quickTray->setProperty("commandsStyled", false);
                }
                const QColor normal = PanelStyle::tokens().iconInk;
                openLast->setIcon(PanelStyle::icon(Glyph::Play, false, normal));
                for (auto *folderMark : folderMarks)
                    folderMark->setPixmap(PanelStyle::icon(Glyph::Folder, false, normal)
                                              .pixmap(QSize(20, 20), folderMark->devicePixelRatioF()));
                for (auto *b : navigation->buttons())
                    static_cast<NavigationButton *>(b)->refreshIcon();
                for (auto *a : trayMenu.actions())
                    if (a->property("deskGlyph").isValid())
                        a->setIcon(PanelStyle::icon(Glyph(a->property("deskGlyph").toInt()), false, normal));
                workspace->refresh();
                for (auto *mark : findChildren<QLabel *>("sectionIcon"))
                    mark->setPixmap(PanelStyle::icon(Glyph(mark->property("sectionIcon").toInt()), false,
                                                     PanelStyle::tokens().link).pixmap({20,20},devicePixelRatioF()));
                notifications.refreshTheme();
                hud.refreshTheme();
                if (toolbox)
                    toolbox->refreshTheme();
                if (memo)
                    memo->refreshTheme();
            },
            [this] {
                if (toolbox)
                    toolbox->setShortcuts(preferences->shortcutText(SettingsPage::PinShortcut),
                                          preferences->shortcutText(SettingsPage::ColorShortcut));
                for (int i : {SettingsPage::CaptureShortcut, SettingsPage::RecordShortcut})
                {
                    auto *tile = shortcutTiles.value(i);
                    const QString key = preferences->shortcutText(i);
                    auto id = i == SettingsPage::CaptureShortcut ? QuickPanel::Area : QuickPanel::Record;
                    for (auto *b : {tile, workspace->actions[id]})
                    {
                        b->setProperty("shortcutLabel",key);
                        b->update();
                    }
                }
            },
            [this] { return rec.busy() || hud.preparing() || selecting || timedScreenshot.busy(); },
            [this](QString msg) { say(msg); }, {}, refreshSurfaces);
        healthLayout->addStretch();
        auto *systemInfo = new SystemInfoPage(tabs);
        tabs->addWidget(systemInfo);
        auto *releases = new UpdateController(cfg, [this]() -> QString {
            if (rec.busy() || hud.preparing() || recordingPlan || selecting || timedScreenshot.busy())
                return "请先完成当前截图或录制，再试一次。";
            cfg.sync();
            if (cfg.status() != QSettings::NoError)
                return "无法保存当前配置。请确认设置存储可写，再重启安装。";
            if (!UpdateController::restartForUpdate())
                return "无法启动更新助手，请重新打开简助手后重试。";
            quitting = true;
            memo->lock();
            qApp->quit();
            return {};
        }, [this](const QString &text, bool warning) {
            if (warning && isVisible())
                say(text, Notification::Tone::Warning);
            else
                tray.showMessage("简助手", text);
        }, tabs);
        auto *toolboxPage = page("工具箱", true);
        toolbox = new Toolbox(toolboxPage, cfg, notifications, this,
                              [this](Toolbox::Tool tool) { runToolbox(tool); });
        memo = new MemoPage(cfg, tabs);
        tabs->addWidget(memo);
        createSkylineSettings = [this, titleRow] { addSkylinePage(*page("晾衣绳", true), skyline, *titleRow); };
        auto extraSection = [settingsLayout] {
            auto *section = new QWidget;
            auto *layout = new QVBoxLayout(section);
            layout->setContentsMargins(0,0,0,0);
            settingsLayout->addWidget(section);
            return layout;
        };
        auto *locks = extraSection();
        auto *updates = extraSection();
        memo->addLockSettings(*locks);
        releases->addUpdateSettings(updates, *updateButton);
        preferences->addNavigation(*settingsLayout,locks->parentWidget(),updates->parentWidget());
        settingsLayout->addStretch();
        auto launch = [this](QuickPanel::Action id, std::function<void()> fn) {
            connect(workspace->actions[id], &QPushButton::clicked, this, [this,fn]{ guard(fn); });
        };
        launch(QuickPanel::Area, [this]{ capture(false, false); });
        launch(QuickPanel::Entire, [this]{ capture(false, true); });
        launch(QuickPanel::Long, [this]{ capture(false, false, true); });
        launch(QuickPanel::Timed, [this]{ capture(false, false, false, CaptureStart::Timing); });
        launch(QuickPanel::Record, [this]{
            if (rec.busy() || recordingPlan)
                go(Recording);
            else
                capture(true, false);
        });
        launch(QuickPanel::FullRecord, [this]{ capture(true, true); });
        launch(QuickPanel::RecordSettings, [this]{ go(Recording); });
        workspace->addTool(Glyph::Pin, "窗口置顶", [this]{ runToolbox(Toolbox::Tool::PinWindow); });
        workspace->addTool(Glyph::Pipette, "颜色拾取", [this]{ runToolbox(Toolbox::Tool::PickColor); });
        workspace->addTool(Glyph::Alarm, "闹钟", [this]{
            go(ToolboxTools);
            if (auto *alarm = tabs->currentWidget()->findChild<QSpinBox *>())
            {
                alarm->setFocus();
                static_cast<QScrollArea *>(tabs->currentWidget())->ensureWidgetVisible(alarm);
            }
        });
        workspace->addTool(Glyph::Memo, "备忘录", [this]{ go(PersonalMemo); });
        workspace->addTool(Glyph::Eye, "健康助手", [this]{ go(Health); });
        auto *monitorTool = workspace->addTool(Glyph::Activity, "系统信息", [this]{ go(SystemInfo); });
        workspace->addTool(Glyph::Settings, "设置", [this]{ go(Settings); });
        workspace->bindFooter(openFolderShortcut, [this]{ go(SystemInfo); });
        workspace->setFolder(output);
        workspace->refresh();
        systemInfo->sampleReady = [this](const SystemSample &sample) {
            taskbarMetrics.setSample(sample);
            workspace->sample(sample);
        };
        preferences->monitorChanged = [this, systemInfo, monitorTool](bool enabled, QList<TaskMetric> items, TaskbarRows rows,
                                                        TaskbarPosition position) {
            if (!enabled && tabs->currentWidget() == systemInfo)
                go(Screenshots);
            navigation->button(SystemInfo)->setVisible(enabled);
            monitorTool->setVisible(enabled);
            workspace->setMonitoring(enabled);
            taskbarMetrics.setMetrics(enabled ? items : QList<TaskMetric>{}, rows, position);
            systemInfo->setTaskbarGpu(items.contains(TaskMetric::Gpu));
            systemInfo->setSamplingEnabled(enabled);
        };
        const auto savedPage = cfg.value("ui/page", int(Screenshots)).toInt();
        // Do not reopen personal records without an explicit action.
        go(navigation->button(savedPage) && savedPage != PersonalMemo ? Page(savedPage) : Screenshots);
        setupTray(openFolderShortcut);
        connectRecordingControls();
        recordingUI();
        timedScreenshot.changed = [this] { refreshTimedScreenshot(); };
        timedScreenshot.completed = [this](const QString &message, const QString &directory, bool warning) {
            timedResult = message;
            timedDirectory = directory;
            refreshTimedScreenshot();
            if (quitting || sessionLocked || suspended)
                return;
            if (isVisible())
                say(message, warning ? Notification::Tone::Warning : Notification::Tone::Info);
            else
                tray.showMessage("定时截图", message);
        };
        refreshTimedScreenshot();
        guard([this] {
            auto e = eyes.reset();
            if (!e.isEmpty())
                say(e);
        });
        const auto flushSettings = [this] { cfg.sync(); };
#if QT_CONFIG(sessionmanager)
        connect(qApp, &QGuiApplication::commitDataRequest, this, flushSettings);
#endif
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this, flushSettings] {
            flushSettings();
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
        workspace->setQuick(cfg.value("ui/quick", true).toBool());
        setupSkyline();
        connect(&tick, &QTimer::timeout, this, [this] {
            const auto now = QDateTime::currentDateTime();
            checkRecordingPlan(now);
            if (timedScreenshot.busy())
                refreshTimedScreenshot();
            else if (rec.busy())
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
        guard([this] {
            applyEyes(false, true);
            if (lastActive && !eyes.hasGamma())
                queueEyeRecovery();
        });
    }
    ~Panel()
    {
        skyline.setRunning(false);
        if (displayPowerNotification)
            UnregisterPowerSettingNotification(displayPowerNotification);
        if (eyeSessionWindow)
            WTSUnRegisterSessionNotification(eyeSessionWindow);
        delete preferences;
    }
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (!nav)
            return;
        const int railWidth = width() < 810 ? 148 : 170;
        if (brand->width() != railWidth)
        {
            brand->setFixedWidth(railWidth);
            side->setFixedWidth(railWidth);
        }
        const bool compact = height() < 600;
        if (compact != (nav->spacing() == 0))
        {
            for (auto *label : groupLabels)
                label->setVisible(!compact);
            nav->setSpacing(compact ? 0 : 4);
            nav->setContentsMargins(12, 0, 12, compact ? 6 : 18);
        }
    }
    void hideEvent(QHideEvent *event) override
    {
        QWidget::hideEvent(event);
        PanelStyle::releaseLandscapes();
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
            if (memo && (m->wParam == WTS_SESSION_LOCK || m->wParam == WTS_CONSOLE_DISCONNECT ||
                         m->wParam == WTS_REMOTE_DISCONNECT))
                memo->lock();
            if (m->wParam == WTS_SESSION_LOCK)
            {
                sessionLocked = true;
                timedScreenshot.cancel("电脑已锁屏，定时截图已停止");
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
                    if (memo)
                        memo->lock();
                    timedScreenshot.cancel("电脑已进入睡眠，定时截图已停止");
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
        {
            if (displayPreview)
                QTimer::singleShot(100,displayPreview,&DisplayPreview::refresh);
            queueEyeRecovery();
            if (rec.capturing() && !activeRecordingDisplays.isEmpty() &&
                !selectedDisplaysAvailable(activeRecordingDisplays, desktopDisplays()))
            {
                rec.stop();
                tray.showMessage("全屏录制", "所选显示器的布局已变化，正在停止录制。");
            }
        }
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
    QTimer::singleShot(0, &panel, &UpdateController::acknowledgeStartup);
    return app.exec();
}
