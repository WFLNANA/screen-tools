#include "capture.h"
#include "eyes.h"
#include "worker.h"
#include <dwmapi.h>
#include <functional>
#include <windows.h>

static QIcon appIcon()
{
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#14655f"));
    p.drawRoundedRect(2, 2, 60, 60, 14, 14);
    p.setPen(QPen(Qt::white, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(13, 17, 38, 27, 4, 4);
    p.drawLine(24, 50, 40, 50);
    p.setBrush(QColor("#a9e7c5"));
    p.setPen(Qt::NoPen);
    p.drawEllipse(22, 25, 11, 11);
    return QIcon(pm);
}
class Panel final : public QWidget
{
    RecordingClient rec;
    Eyes eyes;
    QSettings cfg;
    QSystemTrayIcon tray;
    QMenu trayMenu;
    QTabWidget *tabs = new QTabWidget;
    QLabel *note = new QLabel, *where = new QLabel, *recordState = new QLabel;
    QCheckBox *speaker = new QCheckBox("系统声音"), *mic = new QCheckBox("麦克风"), *blue = new QCheckBox("防蓝光"),
              *green = new QCheckBox("文档柔和绿"), *schedule = new QCheckBox("仅在指定时段启用");
    QSlider *level = new QSlider(Qt::Horizontal);
    QTimeEdit *from = new QTimeEdit, *until = new QTimeEdit;
    QPushButton *startArea = nullptr, *startFull = nullptr, *stop = nullptr, *openLast = nullptr;
    QAction *stopAction = nullptr;
    QElapsedTimer elapsed;
    QString output, last, statusText;
    bool selecting = false, quitting = false, lastActive = false;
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
            b->setProperty("accent", true);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, fn] { guard(fn); });
        return b;
    }
    QVBoxLayout *page(QString name)
    {
        auto *w = new QWidget;
        auto *l = new QVBoxLayout(w);
        l->setContentsMargins(20, 20, 20, 16);
        l->setSpacing(14);
        tabs->addTab(w, name);
        return l;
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
        QString text = statusText;
        if (rec.ready() && elapsed.isValid())
        {
            auto seconds = elapsed.elapsed() / 1000;
            text += QString("   %1:%2").arg(seconds / 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
        }
        recordState->setText(text);
        tray.setToolTip(busy ? "屏幕工具 · " + text : "屏幕工具");
    }
    void capture(bool record, bool full)
    {
        if (selecting || rec.busy())
            return;
        selecting = true;
        auto clear = qScopeGuard([this] { selecting = false; });
        hide();
        QApplication::processEvents();
        DwmFlush();
        auto restore = qScopeGuard([this] {
            if (!rec.busy())
                showPanel();
        });
        DesktopFrame f = freezeDesktop();
        std::optional<QRect> region = f.bounds;
        if (!full)
            region = pickRegion(f);
        if (!region)
            return;
        DwmFlush();
        if (record)
        {
            rec.start(*region, speaker->isChecked(), mic->isChecked(), output);
            elapsed.start();
            recordingUI();
            if (!rec.warnings.isEmpty())
                tray.showMessage("声源提示", rec.warnings.join("；"));
            if (!tray.isSystemTrayAvailable() || !hotkeys.contains(2))
                showPanel();
        }
        else
            editScreenshot(f.image.copy(region->translated(-f.bounds.topLeft())), output, nullptr);
    }
    bool inPeriod() const
    {
        auto n = QTime::currentTime(), a = from->time(), b = until->time();
        return a == b || (a < b ? (n >= a && n < b) : (n >= a || n < b));
    }
    void applyEyes(bool force)
    {
        bool active = blue->isChecked() && (!schedule->isChecked() || inPeriod());
        if (force || active != lastActive)
        {
            QString msg = eyes.gamma(active ? level->value() : 0);
            lastActive = active;
            if (active && !eyes.hasGamma())
            {
                QSignalBlocker block(blue);
                blue->setChecked(false);
                lastActive = false;
            }
            say(msg.isEmpty() ? (active ? "防蓝光已开启" : "防蓝光已关闭") : msg);
        }
    }
    void saveSchedule()
    {
        cfg.setValue("from", from->time());
        cfg.setValue("until", until->time());
        cfg.setValue("schedule", schedule->isChecked());
        applyEyes(false);
    }
    void restoreEyes()
    {
        QString e = eyes.reset();
        QSignalBlocker b(blue), g(green);
        blue->setChecked(eyes.hasGamma());
        green->setChecked(eyes.hasGreen());
        lastActive = blue->isChecked();
        say(e.isEmpty() ? "已恢复工具管理的颜色" : e);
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
        resize(610, 420);
        output = cfg.value("output", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/屏幕工具")
                     .toString();
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(16, 16, 16, 12);
        root->setSpacing(10);
        root->addWidget(tabs, 1);
        auto *s = page("截图");
        label(s, "选择截图范围，完成后可标注、复制或保存为 PNG。");
        auto *r = row(s);
        button(r, "区域截图", [this] { capture(false, false); }, true);
        button(r, "全屏截图", [this] { capture(false, true); });
        s->addStretch();
        label(s, "区域截图快捷键    Ctrl + Alt + A");
        auto *v = page("录屏");
        auto *a = row(v);
        a->addWidget(speaker);
        a->addWidget(mic);
        a->addStretch();
        speaker->setChecked(cfg.value("speaker", true).toBool());
        mic->setChecked(cfg.value("mic", false).toBool());
        connect(speaker, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("speaker", x); });
        connect(mic, &QCheckBox::toggled, this, [this](bool x) { cfg.setValue("mic", x); });
        auto *vr = row(v);
        startArea = button(vr, "录制区域", [this] { capture(true, false); }, true);
        startFull = button(vr, "录制全屏", [this] { capture(true, true); });
        stop = button(vr, "停止并保存", [this] { rec.stop(); });
        recordState->setWordWrap(true);
        v->addWidget(recordState);
        v->addStretch();
        auto *r2 = row(v);
        openLast = button(r2, "播放上次录像", [this] {
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(last)))
                say("无法打开默认播放器");
        });
        last = cfg.value("last").toString();
        openLast->setEnabled(QFileInfo(last).isFile());
        button(r2, "恢复中断录像", [this] { recover(); });
        label(v, "开始区域录制 / 停止    Ctrl + Alt + R");
        auto *e = page("护眼");
        auto *er = row(e);
        er->addWidget(blue);
        level->setRange(1, 5);
        level->setValue(cfg.value("strength", 3).toInt());
        level->setAccessibleName("防蓝光强度");
        er->addWidget(new QLabel("强度"));
        er->addWidget(level);
        auto *value = new QLabel(QString::number(level->value()));
        er->addWidget(value);
        auto *sr = row(e);
        sr->addWidget(schedule);
        from->setDisplayFormat("HH:mm");
        until->setDisplayFormat("HH:mm");
        from->setTime(cfg.value("from", QTime(20, 0)).toTime());
        until->setTime(cfg.value("until", QTime(7, 0)).toTime());
        sr->addWidget(from);
        sr->addWidget(new QLabel("至"));
        sr->addWidget(until);
        schedule->setChecked(cfg.value("schedule", false).toBool());
        e->addWidget(green);
        label(e, "文档绿作用于使用 Windows 系统底色的窗口。HDR 显示器可使用系统夜间模式。");
        auto *ec = row(e);
        button(ec, "恢复原色", [this] { restoreEyes(); });
        button(ec, "系统夜间模式", [] { QDesktopServices::openUrl(QUrl("ms-settings:nightlight")); });
        connect(blue, &QCheckBox::toggled, this, [this] { guard([this] { applyEyes(true); }); });
        connect(level, &QSlider::valueChanged, this, [=](int x) {
            value->setText(QString::number(x));
            cfg.setValue("strength", x);
            if (blue->isChecked())
                guard([this] { applyEyes(true); });
        });
        connect(green, &QCheckBox::toggled, this, [this](bool x) {
            guard([this, x] {
                auto m = eyes.green(x);
                say(m.isEmpty() ? (x ? "文档绿已开启" : "文档绿已关闭") : m);
                QSignalBlocker block(green);
                green->setChecked(eyes.hasGreen());
            });
        });
        connect(schedule, &QCheckBox::toggled, this, [this] { guard([this] { saveSchedule(); }); });
        for (auto *w : {from, until})
            connect(w, &QTimeEdit::timeChanged, this, [this] { guard([this] { saveSchedule(); }); });
        auto *path = row(root);
        where->setTextInteractionFlags(Qt::TextSelectableByMouse);
        where->setWordWrap(true);
        where->setText("保存到  " + QDir::toNativeSeparators(output));
        path->addWidget(where, 1);
        button(path, "更改目录", [this] {
            if (rec.busy())
            {
                say("录制结束后可更改目录");
                return;
            }
            auto d = QFileDialog::getExistingDirectory(this, "选择保存目录", output);
            if (!d.isEmpty())
            {
                output = d;
                cfg.setValue("output", d);
                where->setText("保存到  " + QDir::toNativeSeparators(d));
            }
        });
        button(path, "打开目录", [this] {
            QDir().mkpath(output);
            QDesktopServices::openUrl(QUrl::fromLocalFile(output));
        });
        note->setWordWrap(true);
        root->addWidget(note);
        say("关闭面板后可从系统托盘打开。");
        tray.setContextMenu(&trayMenu);
        trayMenu.addAction("打开面板", this, [this] { showPanel(); });
        trayMenu.addAction("区域截图", this, [this] { guard([this] { capture(false, false); }); });
        trayMenu.addAction("录制区域", this, [this] { guard([this] { capture(true, false); }); });
        stopAction = trayMenu.addAction("停止并保存", this, [this] { rec.stop(); });
        trayMenu.addAction("护眼设置", this, [this] {
            tabs->setCurrentIndex(2);
            showPanel();
        });
        trayMenu.addSeparator();
        trayMenu.addAction("退出", this, [this] { requestExit(); });
        connect(&tray, &QSystemTrayIcon::activated, this, [this](auto why) {
            if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick)
                showPanel();
        });
        tray.show();
        rec.status = [this](QString s) {
            if (s.contains("声源") || s.contains("系统声音：") || s.contains("麦克风："))
                tray.showMessage("录屏声音", s);
            statusText = s;
            recordingUI();
        };
        rec.done = [this](QString path, QString msg) {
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
                tabs->setCurrentIndex(1);
                showPanel();
            }
        };
        statusText = "待机";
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
            ShowWindow(w, SW_RESTORE);
            SetForegroundWindow(w);
        }
        CloseHandle(mutex);
        return 0;
    }
    a.setStyle("Fusion");
    a.setFont(QFont("Microsoft YaHei UI", 10));
    a.setStyleSheet(
        "QWidget{color:#183337;} QWidget#panel{background:#f4f7f6;} QTabWidget::pane{background:white;border:1px solid "
        "#cad6d2;border-radius:7px;} QTabBar::tab{padding:10px 24px;background:#e9efec;} "
        "QTabBar::tab:selected{background:#d9ece5;color:#0a5146;} QPushButton{padding:7px 13px;border:1px solid "
        "#b3c6bf;border-radius:5px;background:#f7faf8;} QPushButton:hover{background:#e2f0e9;} "
        "QPushButton:focus{border:2px solid #267d6e;} "
        "QPushButton[accent=true],QPushButton:checked{background:#176658;color:white;} "
        "QPushButton:disabled{color:#72817b;background:#e8eeeb;} QCheckBox{spacing:7px;} QTimeEdit{padding:4px;}");
    Panel panel;
    panel.setObjectName("panel");
    panel.show();
    int r = a.exec();
    if (mutex)
        CloseHandle(mutex);
    return r;
}
