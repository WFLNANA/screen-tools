#include "capture.h"
#include "eyes.h"
#include "panelstyle.h"
#include "preview.h"
#include "recordhud.h"
using PanelStyle::Glyph;
#include "worker.h"
#include <dwmapi.h>
#include <functional>
#include <windows.h>

static QIcon appIcon()
{
    return PanelStyle::icon(Glyph::Screenshot, true);
}
class Panel final : public QWidget
{
    RecordingClient rec;
    RecordHud hud;
    Eyes eyes;
    QSettings cfg;
    QSystemTrayIcon tray;
    QMenu trayMenu;
    QStackedWidget *tabs = new QStackedWidget;
    QButtonGroup *navigation = new QButtonGroup(this);
    QLabel *note = new QLabel, *recordState = new QLabel;
    PanelStyle::FolderLabel *where = new PanelStyle::FolderLabel;
    QCheckBox *speaker = PanelStyle::toggle("系统声音"), *mic = PanelStyle::toggle("麦克风"),
              *blue = PanelStyle::toggle("防蓝光模式"), *green = PanelStyle::toggle("豆沙绿护眼"),
              *fullPause = PanelStyle::toggle("全屏暂停护眼");
    QComboBox *mode = new QComboBox;
    QTimeEdit *from = new QTimeEdit, *until = new QTimeEdit;
    QFrame *timeRow = new QFrame;
    QLabel *docSample = new QLabel;
    QButtonGroup *levels = new QButtonGroup(this);
    QPushButton *startArea = nullptr, *startFull = nullptr, *stop = nullptr, *openLast = nullptr;
    QAction *stopAction = nullptr, *pauseAction = nullptr;
    QElapsedTimer elapsed;
    qint64 pausedTime = 0;
    bool counting = false;
    QString output, last, statusText;
    int strength = 3;
    bool selecting = false, quitting = false, lastActive = false, greenActive = false, wasFull = false;
    QTimer tick;
    QList<int> hotkeys;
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
        note->setToolTip(s);
        note->setVisible(!s.trimmed().isEmpty());
    }
    void showPanel()
    {
        showNormal();
        raise();
        activateWindow();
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
        l->setContentsMargins(18, 3, 18, 15);
        l->setSpacing(10);
        auto *title = new QLabel(name);
        title->setObjectName("heading");
        l->addWidget(title);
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
        auto *frame = new QFrame;
        frame->setObjectName("whiteCard");
        parent->addWidget(frame);
        auto *l = new QVBoxLayout(frame);
        l->setContentsMargins(16, 12, 16, 12);
        l->setSpacing(8);
        return l;
    }
    void go(int index)
    {
        tabs->setCurrentIndex(index);
        if (auto *b = navigation->button(index))
            b->setChecked(true);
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
        bool busy = rec.busy();
        startArea->setEnabled(!busy);
        startFull->setEnabled(!busy);
        stop->setEnabled(rec.capturing());
        stopAction->setEnabled(rec.capturing());
        speaker->setEnabled(!busy);
        mic->setEnabled(!busy);
        pauseAction->setEnabled(rec.ready() || rec.paused());
        pauseAction->setText(rec.paused() ? "继续录制" : "暂停录制");
        bool running = rec.ready() && !rec.paused();
        if (running && !counting)
        {
            elapsed.start();
            counting = true;
        }
        if (!running && counting)
        {
            pausedTime += elapsed.elapsed();
            counting = false;
        }
        QString value = statusText;
        if (busy && (running || rec.paused()))
        {
            auto sec = (pausedTime + (counting ? elapsed.elapsed() : 0)) / 1000;
            value += QString("   %1:%2").arg(sec / 60, 2, 10, QChar('0')).arg(sec % 60, 2, 10, QChar('0'));
        }
        recordState->setText(value);
        tray.setToolTip(busy ? "屏幕工具 · " + value : "屏幕工具");
    }
    void capture(bool record, bool full)
    {
        if (selecting || rec.busy() || hud.preparing())
            return;
        selecting = true;
        auto clear = qScopeGuard([this] { selecting = false; });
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
            captureScreenshot(frame, output, full);
            return;
        }
        std::optional<QRect> selected = full ? std::optional<QRect>(frame.bounds) : pickRegion(frame);
        if (!selected)
            return;
        const QRect region = *selected;
        DwmFlush();
        hud.prepare(
            region, speaker->isChecked(), mic->isChecked(),
            [this, region](bool system, bool microphone) {
                guard([this, region, system, microphone] {
                    speaker->setChecked(system);
                    mic->setChecked(microphone);
                    pausedTime = 0;
                    counting = false;
                    rec.start(region, system, microphone, output);
                    recordingUI();
                });
            },
            [this, reopen] {
                if (reopen)
                    showPanel();
            });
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
    void applyEyes(bool force)
    {
        bool fullscreen = fullPause->isChecked() && fullscreenOther();
        bool active = blue->isChecked() && (mode->currentIndex() == 0 || inPeriod()) && !fullscreen;
        bool doc = green->isChecked() && !fullscreen;
        QStringList errors;
        if (force || active != lastActive)
        {
            QString msg = eyes.gamma(active ? strength : 0);
            lastActive = active;
            if (active && !eyes.hasGamma())
            {
                QSignalBlocker b(blue);
                blue->setChecked(false);
                lastActive = false;
            }
            if (!msg.isEmpty())
                errors << msg;
        }
        if (doc != greenActive)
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
        else if (force || wasFull != fullscreen)
            say({});
        wasFull = fullscreen;
        if (docSample->property("colored").isValid() && docSample->property("colored").toBool() == greenActive)
            return;
        docSample->setProperty("colored", greenActive);
        docSample->setStyleSheet(
            QString("QLabel{color:#596575;background:%1;border:1px solid #d7dee6;border-radius:5px;padding:10px;}")
                .arg(greenActive ? "#cce8cf" : "#f9fafb"));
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
        bool ok;
        auto n = QInputDialog::getItem(this, "恢复录像", "选择录制时间", names, 0, false, &ok);
        if (ok)
        {
            rec.recover(root.filePath(n));
            recordingUI();
        }
    }
    void requestExit()
    {
        if (hud.preparing())
            hud.cancelPreparation();
        if (rec.busy())
        {
            if (QMessageBox::question(this, "结束录制并退出", "保存当前录像后退出？") == QMessageBox::Yes)
            {
                quitting = true;
                rec.stop();
            }
            return;
        }
        quitting = true;
        qApp->quit();
    }

  public:
    Panel() : tray(appIcon())
    {
        setWindowTitle("屏幕工具");
        setWindowIcon(appIcon());
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);
        setObjectName("panel");
        setStyleSheet(PanelStyle::stylesheet());
        resize(844, 505);
        setMinimumSize(690, 445);
        output = cfg.value("output", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/屏幕工具")
                     .toString();
        auto *shell = new QHBoxLayout(this);
        shell->setContentsMargins(1, 1, 1, 1);
        shell->setSpacing(0);
        auto *side = new QFrame;
        side->setObjectName("sidebar");
        side->setFixedWidth(144);
        shell->addWidget(side);
        auto *nav = new QVBoxLayout(side);
        nav->setContentsMargins(10, 17, 10, 14);
        nav->setSpacing(7);
        auto *badge = new QHBoxLayout;
        badge->setContentsMargins(5, 0, 0, 12);
        auto *mark = new QLabel;
        mark->setPixmap(appIcon().pixmap(30, 30));
        badge->addWidget(mark);
        badge->addWidget(text("屏幕工具", "brand"));
        badge->addStretch();
        nav->addLayout(badge);
        auto navItem = [&](int index, Glyph graphic, QString title) {
            auto *b = new QToolButton;
            b->setObjectName("navItem");
            b->setIcon(PanelStyle::icon(graphic));
            b->setIconSize({19, 19});
            b->setText("  " + title);
            b->setAccessibleName(title);
            b->setCursor(Qt::PointingHandCursor);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            b->setCheckable(true);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setMinimumHeight(37);
            navigation->addButton(b, index);
            nav->addWidget(b);
        };
        navItem(0, Glyph::Toolbox, "工具箱");
        navItem(1, Glyph::Video, "录屏");
        navItem(2, Glyph::Eye, "护眼模式");
        nav->addStretch();
        QPushButton *folderShortcut = button(nav, "打开保存目录", [this] {
            QDir().mkpath(output);
            QDesktopServices::openUrl(QUrl::fromLocalFile(output));
        });
        folderShortcut->setObjectName("link");
        folderShortcut->setIcon(PanelStyle::icon(Glyph::Folder));
        auto *body = new QFrame;
        body->setObjectName("panelBody");
        shell->addWidget(body, 1);
        auto *root = new QVBoxLayout(body);
        root->setContentsMargins(6, 0, 6, 8);
        root->setSpacing(0);
        root->addWidget(new PanelStyle::TitleBar);
        root->addWidget(tabs, 1);
        connect(navigation, &QButtonGroup::idClicked, this, [this](int i) { go(i); });
        auto *home = page("工具箱");
        home->addSpacing(5);
        home->addWidget(text("效率工具", "section"));
        auto *grid = new QGridLayout;
        grid->setSpacing(10);
        home->addLayout(grid);
        auto tile = [&](int i, Glyph glyph, QString name, QString detail, std::function<void()> fn) {
            auto *b = PanelStyle::toolCard(glyph, name, detail);
            grid->addWidget(b, i / 2, i % 2);
            if (i == 0)
                b->setToolTip("区域截图   Ctrl + Alt + A");
            if (i == 2)
                b->setToolTip("开始或停止录屏   Ctrl + Alt + R");
            connect(b, &QPushButton::clicked, this, [this, fn] { guard(fn); });
        };
        tile(0, Glyph::Screenshot, "截图", "快捷截图工具", [this] { capture(false, false); });
        tile(1, Glyph::Fullscreen, "截全屏", "一键截取全部屏幕", [this] { capture(false, true); });
        tile(2, Glyph::Video, "录屏", "录制画面与声音", [this] { capture(true, false); });
        tile(3, Glyph::Eye, "护眼模式", "防蓝光与豆沙绿护眼", [this] { go(2); });
        home->addSpacing(9);
        home->addWidget(text("保存设置", "section"));
        auto *saveBox = card(home);
        auto *path = row(saveBox);
        path->addWidget(text("保存位置", "cardName"));
        where->setObjectName("pathLabel");
        where->setPath(output);
        path->addWidget(where, 1);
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
        auto *v = page("录屏");
        auto *modes = row(v);
        startArea = PanelStyle::toolCard(Glyph::Video, "区域录制", "拖动选取录制区域");
        modes->addWidget(startArea);
        startFull = PanelStyle::toolCard(Glyph::Fullscreen, "全屏录制", "录制整个桌面");
        modes->addWidget(startFull);
        connect(startArea, &QPushButton::clicked, this, [this] { guard([this] { capture(true, false); }); });
        connect(startFull, &QPushButton::clicked, this, [this] { guard([this] { capture(true, true); }); });
        auto *audio = card(v);
        audio->addWidget(text("录制声音", "section"));
        auto *ar = row(audio);
        ar->addWidget(text("系统声音", "cardName"));
        ar->addWidget(speaker);
        ar->addSpacing(22);
        ar->addWidget(text("麦克风", "cardName"));
        ar->addWidget(mic);
        ar->addStretch();
        speaker->setChecked(cfg.value("speaker", true).toBool());
        mic->setChecked(cfg.value("mic", false).toBool());
        connect(speaker, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("speaker", x); });
        connect(mic, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("mic", x); });
        auto *files = card(v);
        files->addWidget(text("录制状态", "section"));
        auto *current = row(files);
        recordState->setWordWrap(true);
        recordState->setObjectName("muted");
        current->addWidget(recordState, 1);
        stop = button(current, "停止并保存", [this] { rec.stop(); });
        auto *actions = row(files);
        openLast = button(actions, "预览上次录像", [this] { previewRecording(last, this); });
        openLast->setIcon(PanelStyle::icon(Glyph::Play));
        last = cfg.value("last").toString();
        openLast->setEnabled(QFileInfo(last).isFile());
        button(actions, "恢复中断录像", [this] { recover(); });
        actions->addStretch();
        v->addStretch();
        auto *e = page("护眼模式");
        auto *outer = row(e);
        outer->setAlignment(Qt::AlignTop);
        auto *filter = card(outer);
        toggleRow(filter, "防蓝光模式", blue);
        filter->addWidget(text("调整屏幕色调，降低蓝色通道强度。"));
        filter->addSpacing(9);
        filter->addWidget(text("强度设置", "section"));
        auto *sr = row(filter);
        sr->setSpacing(3);
        strength = qBound(1, cfg.value("strength", 3).toInt(), 5);
        for (int i = 1; i <= 5; i++)
        {
            auto *b = new QToolButton;
            b->setObjectName("level");
            b->setAccessibleName(QString("强度 %1 档").arg(i));
            b->setToolTip(b->accessibleName());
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
            bar.addPixmap(stripe(QColor("#cbd1dd")), QIcon::Normal, QIcon::Off);
            bar.addPixmap(stripe(QColor("#4f8ff0")), QIcon::Normal, QIcon::On);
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
        filter->addSpacing(6);
        filter->addWidget(text("开启模式", "section"));
        mode->addItems({"全天开启", "自定义时段"});
        mode->setAccessibleName("开启模式");
        mode->setCurrentIndex(cfg.value("schedule", false).toBool() ? 1 : 0);
        filter->addWidget(mode);
        auto *timeLayout = new QHBoxLayout(timeRow);
        timeLayout->setContentsMargins(0, 0, 0, 0);
        for (auto *w : {from, until})
        {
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
        auto *doc = card(outer);
        toggleRow(doc, "豆沙绿护眼", green);
        doc->addWidget(text("将使用系统底色的文档背景调为豆沙绿。"));
        doc->addSpacing(7);
        docSample->setText("文档颜色预览");
        docSample->setAlignment(Qt::AlignCenter);
        docSample->setMinimumHeight(42);
        doc->addWidget(docSample);
        doc->addSpacing(10);
        toggleRow(doc, "全屏暂停护眼", fullPause);
        fullPause->setChecked(cfg.value("fullPause", false).toBool());
        doc->addWidget(text("退出全屏后自动恢复。"));
        doc->addStretch();
        auto *eyeActions = row(e);
        button(eyeActions, "恢复原色", [this] { restoreEyes(); });
        button(eyeActions, "系统夜间模式", [] { QDesktopServices::openUrl(QUrl("ms-settings:nightlight")); });
        eyeActions->addStretch();
        e->addStretch();
        connect(blue, &QCheckBox::toggled, this, [this] { guard([this] { applyEyes(true); }); });
        connect(green, &QCheckBox::toggled, this, [this] { guard([this] { applyEyes(false); }); });
        connect(fullPause, &QCheckBox::toggled, this, [this](bool b) {
            cfg.setValue("fullPause", b);
            guard([this] { applyEyes(false); });
        });
        connect(mode, &QComboBox::currentIndexChanged, this, [this] { guard([this] { saveSchedule(); }); });
        for (auto *w : {from, until})
            connect(w, &QTimeEdit::timeChanged, this, [this] { guard([this] { saveSchedule(); }); });
        auto *notice = new QHBoxLayout;
        notice->setContentsMargins(18, 0, 18, 0);
        note->setObjectName("notice");
        note->setWordWrap(true);
        notice->addWidget(note);
        root->addLayout(notice);
        say({});
        go(0);
        tray.setContextMenu(&trayMenu);
        trayMenu.addAction("打开面板", this, [this] { showPanel(); });
        trayMenu.addAction("区域截图", this, [this] { guard([this] { capture(false, false); }); });
        trayMenu.addAction("录制区域", this, [this] { guard([this] { capture(true, false); }); });
        pauseAction = trayMenu.addAction("暂停录制", this, [this] { rec.setPaused(!rec.paused()); });
        stopAction = trayMenu.addAction("停止并保存", this, [this] { rec.stop(); });
        trayMenu.addAction("护眼设置", this, [this] {
            go(2);
            showPanel();
        });
        trayMenu.addSeparator();
        trayMenu.addAction("退出", this, [this] { requestExit(); });
        connect(&tray, &QSystemTrayIcon::activated, this, [this](auto why) {
            if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick)
                showPanel();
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
                    QMessageBox::information(this, "录制结果", msg.left(500));
                qApp->quit();
            }
            else
            {
                go(1);
                showPanel();
                if (!path.isEmpty())
                    QTimer::singleShot(0, this, [this, path] { previewRecording(path, this); });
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
        for (int i : {1, 2})
        {
            if (RegisterHotKey(reinterpret_cast<HWND>(winId()), i, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT,
                               i == 1 ? 'A' : 'R'))
                hotkeys << i;
            else
                say(QString("快捷键 Ctrl + Alt + %1 已被占用，可使用面板或托盘。").arg(i == 1 ? "A" : "R"));
        }
        connect(&tick, &QTimer::timeout, this, [this] {
            recordingUI();
            guard([this] { applyEyes(false); });
        });
        tick.start(1000);
    }
    ~Panel()
    {
        for (int id : hotkeys)
            UnregisterHotKey(reinterpret_cast<HWND>(winId()), id);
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
        if (m->message == WM_HOTKEY)
        {
            int id = int(m->wParam);
            QTimer::singleShot(0, this, [this, id] {
                guard([this, id] {
                    if (hud.preparing())
                    {
                        if (id == 2)
                            hud.cancelPreparation();
                        return;
                    }
                    if (id == 2 && rec.busy())
                        rec.stop();
                    else
                        capture(id == 2, false);
                });
            });
            *result = 0;
            return true;
        }
        if (m->message == WM_DISPLAYCHANGE)
        {
            QTimer::singleShot(200, this, [this] {
                guard([this] {
                    if (blue->isChecked())
                    {
                        blue->setChecked(false);
                        say("显示器配置已更改，防蓝光已暂停");
                    }
                    else
                        eyes.gamma(0);
                });
            });
        }
        if (m->message == WM_NCHITTEST && isVisible())
        {
            const QPoint pos = mapFromGlobal(QCursor::pos());
            const int margin = 6;
            bool l = pos.x() < margin, r = pos.x() >= width() - margin, t = pos.y() < margin,
                 b = pos.y() >= height() - margin;
            if (rect().contains(pos) && (l || r || t || b))
            {
                *result = l   ? (t   ? HTTOPLEFT
                                 : b ? HTBOTTOMLEFT
                                     : HTLEFT)
                          : r ? (t   ? HTTOPRIGHT
                                 : b ? HTBOTTOMRIGHT
                                     : HTRIGHT)
                          : t ? HTTOP
                              : HTBOTTOM;
                return true;
            }
        }
        return QWidget::nativeEvent(kind, message, result);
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
    a.setWindowIcon(appIcon());
    a.setQuitOnLastWindowClosed(false);
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\DeskTools.ScreenDesk.5643");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        HWND w = FindWindowW(nullptr, L"屏幕工具");
        if (w)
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
                    QMessageBox::information(nullptr, "屏幕工具",
                                             "另一版本正在运行。请先从系统托盘退出旧版，再打开此版本。");
                    CloseHandle(mutex);
                    return 0;
                }
            }
            ShowWindow(w, SW_RESTORE);
            SetForegroundWindow(w);
        }
        CloseHandle(mutex);
        return 0;
    }
    a.setStyle("Fusion");
    a.setFont(QFont("Microsoft YaHei UI", 10));
    QPalette palette = a.style()->standardPalette();
    palette.setColor(QPalette::Window, Qt::white);
    palette.setColor(QPalette::WindowText, QColor("#202534"));
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::Text, QColor("#202534"));
    palette.setColor(QPalette::Highlight, QColor("#3986f6"));
    a.setPalette(palette);
    Panel panel;
    panel.setObjectName("panel");
    panel.show();
    int r = a.exec();
    if (mutex)
        CloseHandle(mutex);
    return r;
}
