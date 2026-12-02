#include "settingspage.h"
#include "panelstyle.h"
#include <windows.h>

namespace
{
const QString runKey = QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
const QString runName = QStringLiteral("DeskTools.ScreenDesk");
QString startupCommand()
{
    const QString path = qEnvironmentVariable("DESKTOOLS_LAUNCHER_PATH", QCoreApplication::applicationFilePath());
    return QStringLiteral("\"%1\" --startup").arg(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()));
}
QVBoxLayout *section(QBoxLayout *parent, QString name)
{
    auto *frame = PanelStyle::surfaceCard();
    auto *box = new QVBoxLayout(frame);
    box->setContentsMargins(18, 12, 18, 12);
    box->setSpacing(6);
    auto *heading = new QLabel(name);
    heading->setObjectName("section");
    heading->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    box->addWidget(heading);
    parent->addWidget(frame, 1);
    return box;
}
QHBoxLayout *line(QVBoxLayout *box)
{
    auto *r = new QHBoxLayout;
    r->setSpacing(8);
    box->addLayout(r);
    return r;
}
QLabel *statusLabel(QVBoxLayout *box)
{
    auto *l = new QLabel;
    l->setObjectName("muted");
    l->setWordWrap(true);
    box->addWidget(l);
    return l;
}
QString shortcutKey(int i)
{
    return i ? "keys/record" : "keys/capture";
}
QKeySequence defaultKey(int i)
{
    return QKeySequence(i ? "Ctrl+Alt+R" : "Ctrl+Alt+A");
}
} // namespace
SettingsPage::SettingsPage(QVBoxLayout *layout, QVBoxLayout *healthLayout, QSettings &settings, WId handle, QObject *parent,
                           std::function<void()> themeChanged, std::function<void()> keysChanged,
                           std::function<bool()> recording, std::function<void(QString)> notification,
                           QString startupKey)
    : QObject(parent), cfg(settings), window(handle), refreshTheme(themeChanged), refreshBadges(keysChanged),
      busy(recording), notify(notification)
{
    auto *top = new QHBoxLayout;
    top->setSpacing(12);
    layout->addLayout(top, 3);
    auto *appearance = section(top, "外观与启动");
    appearance->addStretch();
    auto *r = line(appearance);
    r->addWidget(new QLabel("主题"));
    theme = PanelStyle::choiceBox();
    theme->setAccessibleName("主题");
    theme->addItems({"浅色", "深色", "跟随系统"});
    theme->setMinimumWidth(112);
    r->addStretch();
    r->addWidget(theme);
    appearance->addSpacing(6);
    auto *login = line(appearance);
    login->addWidget(new QLabel("登录 Windows 时启动"));
    login->addStretch();
    startup = PanelStyle::toggle("开机自启动");
    login->addWidget(startup);
    appearance->addStretch();
    if (startupKey.isEmpty())
        startupKey = runKey;
    QSettings run(startupKey, QSettings::NativeFormat);
    startup->setChecked(run.contains(runName));
    if (startup->isChecked() && !qEnvironmentVariableIsEmpty("DESKTOOLS_LAUNCHER_PATH") &&
        run.value(runName).toString() != startupCommand())
        run.setValue(runName, startupCommand());
    connect(startup, &QCheckBox::toggled, this, [this, startupKey](bool on) {
        QSettings registry(startupKey, QSettings::NativeFormat);
        if (on)
            registry.setValue(runName, startupCommand());
        else
            registry.remove(runName);
        registry.sync();
        if (registry.status() != QSettings::NoError)
        {
            QSignalBlocker block(startup);
            startup->setChecked(!on);
            notify("无法更改当前用户的启动项");
        }
    });
    theme->setCurrentIndex(qBound(0, cfg.value("ui/theme", 0).toInt(), 2));
    connect(theme, &QComboBox::currentIndexChanged, this, [this](int n) {
        cfg.setValue("ui/theme", n);
        updateTheme();
    });
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (theme->currentIndex() == 2)
            updateTheme();
    });
    auto *keys = section(top, "全局快捷键");
    keys->addStretch();
    for (int i = 0; i < 2; ++i)
    {
        QString label = i ? "开始 / 停止录屏" : "区域截图";
        keys->addWidget(new QLabel(label));
        auto *row = line(keys);
        auto *edit = new QPushButton;
        editors[i] = edit;
        edit->setCheckable(true);
        edit->setCursor(Qt::PointingHandCursor);
        edit->setAccessibleName(label + "快捷键");
        edit->setToolTip("点击后按下新的组合键");
        edit->installEventFilter(this);
        row->addWidget(edit, 1);
        auto *clear = new QPushButton("清除");
        clear->setAccessibleName("清除" + label + "快捷键");
        clear->setCursor(Qt::PointingHandCursor);
        row->addWidget(clear);
        sequences[i] = QKeySequence::fromString(
            cfg.value(shortcutKey(i), defaultKey(i).toString(QKeySequence::PortableText)).toString(),
            QKeySequence::PortableText);
        showShortcut(i);
        connect(edit, &QPushButton::clicked, this, [this, i](bool checked) {
            finishShortcutEdit();
            if (checked)
            {
                listening = i;
                editors[i]->setChecked(true);
                editors[i]->setFocus();
                editors[i]->setText("请按组合键…");
                keyStatus->setText("按下组合键即可保存，Esc 取消。");
            }
        });
        connect(clear, &QPushButton::clicked, this, [this, i] {
            finishShortcutEdit();
            applyShortcut(i, {}, true);
        });
    }
    keyStatus = statusLabel(keys);
    keyStatus->setText("点击快捷键即可修改。");
    keys->addStretch();
    auto *power = section(healthLayout, "定时关机");
    healthLayout->setStretchFactor(power->parentWidget(), 0);
    auto *controls = line(power);
    repeat = PanelStyle::choiceBox();
    repeat->setAccessibleName("关机频率");
    repeat->setMinimumWidth(104);
    repeat->addItems({"仅一次", "每天"});
    controls->addWidget(repeat);
    shutdownMode = PanelStyle::choiceBox();
    shutdownMode->setAccessibleName("关机方式");
    shutdownMode->setMinimumWidth(112);
    shutdownMode->addItem("直接关闭", true);
    shutdownMode->addItem("提醒关闭", false);
    shutdownMode->setCurrentIndex(shutdownMode->findData(cfg.value("power/direct", false).toBool()));
    shutdownMode->setToolTip("直接关闭会在到点时关机；提醒关闭会先显示可取消的 60 秒倒计时。");
    controls->addWidget(shutdownMode);
    when = new QDateTimeEdit;
    when->setAccessibleName("关机时间");
    PanelStyle::styleTimeEditor(when);
    controls->addWidget(when, 1);
    repeat->setCurrentIndex(cfg.value("power/daily", false).toBool() ? 1 : 0);
    auto saved = cfg.value("power/next").toDateTime();
    when->setDateTime(saved.isValid() ? saved : QDateTime::currentDateTime().addSecs(3600));
    auto format = [this] { when->setDisplayFormat(repeat->currentIndex() ? "HH:mm" : "yyyy-MM-dd HH:mm"); };
    format();
    connect(repeat, &QComboBox::currentIndexChanged, this, format);
    auto *actions = line(power);
    powerStatus = new QLabel;
    powerStatus->setObjectName("muted");
    powerStatus->setWordWrap(true);
    actions->addWidget(powerStatus, 1);
    arm = new QPushButton;
    arm->setObjectName("accent");
    actions->addWidget(arm);
    cancel = new QPushButton("取消计划");
    actions->addWidget(cancel);
    connect(arm, &QPushButton::clicked, this, &SettingsPage::armSchedule);
    connect(cancel, &QPushButton::clicked, this, [this] {
        dismissCountdown();
        cfg.setValue("power/enabled", false);
        scheduleMessage = "关机计划已取消";
        updateScheduleView();
    });
    powerOff = [this] {
        wchar_t directory[MAX_PATH]{};
        if (!GetSystemDirectoryW(directory, MAX_PATH))
        {
            report("无法定位系统关机程序");
            return;
        }
        auto *proc = new QProcess(this);
        connect(proc, &QProcess::errorOccurred, this, [this, proc](auto e) {
            if (e == QProcess::FailedToStart)
            {
                report("Windows 未能启动关机程序");
                proc->deleteLater();
            }
        });
        connect(proc, &QProcess::finished, this, [this, proc](int code, auto) {
            if (code)
                report("Windows 未能执行关机，请检查系统策略或权限");
            proc->deleteLater();
        });
        proc->start(QDir(QString::fromWCharArray(directory)).filePath("shutdown.exe"), {"/s", "/t", "0"});
    };
    updateScheduleView();
    auto *monitorBox = section(layout, "系统信息");
    auto *monitorRow = line(monitorBox);
    monitorRow->addWidget(new QLabel("启用系统信息"));
    monitor = PanelStyle::toggle("启用系统信息");
    monitorRow->addWidget(monitor);
    monitor->setChecked(cfg.value("monitor/enabled", true).toBool());
    monitorRow->addStretch();
    auto addChoice = [this, monitorRow](const QString &title, const QString &key,
                                        std::initializer_list<std::pair<QString, int>> options) {
        auto *label = new QLabel(title);
        auto *choice = PanelStyle::choiceBox();
        label->setBuddy(choice);
        choice->setAccessibleName(title);
        for (const auto &[text, value] : options)
            choice->addItem(text, value);
        choice->setMinimumWidth(96);
        choice->setCurrentIndex(qMax(0, choice->findData(cfg.value(key, 0).toInt())));
        monitorRow->addWidget(label);
        monitorRow->addWidget(choice);
        connect(choice, &QComboBox::currentIndexChanged, this, [this, choice, key] {
            cfg.setValue(key, choice->currentData());
            applyMonitorSettings();
        });
        return choice;
    };
    taskbarRows = addChoice("任务栏行数", "monitor/taskbar/rows",
                            {{"自动", int(TaskbarRows::Automatic)}, {"单行", int(TaskbarRows::Single)},
                             {"双行", int(TaskbarRows::Double)}});
    taskbarPosition = addChoice("任务栏位置", "monitor/taskbar/position",
                                {{"默认", int(TaskbarPosition::Default)}, {"最左侧", int(TaskbarPosition::Left)},
                                 {"最右侧", int(TaskbarPosition::Right)}});
    auto *items = line(monitorBox);
    items->addWidget(new QLabel("任务栏显示"));
    for (const auto &option : taskMetricOptions)
    {
        auto *chip = new QPushButton(QString::fromUtf8(option.label));
        chip->setAccessibleName("任务栏显示" + chip->text());
        chip->setCheckable(true);
        chip->setCursor(Qt::PointingHandCursor);
        const QString key = QStringLiteral("monitor/taskbar/") + option.key;
        chip->setChecked(cfg.value(key, option.enabledByDefault).toBool());
        items->addWidget(chip);
        metricButtons.append(chip);
        connect(chip, &QPushButton::toggled, this, [this, key](bool on) {
            cfg.setValue(key, on);
            applyMonitorSettings();
        });
    }
    items->addStretch();
    connect(monitor, &QCheckBox::toggled, this, [this](bool on) {
        cfg.setValue("monitor/enabled", on);
        applyMonitorSettings();
    });
}
void SettingsPage::applyMonitorSettings()
{
    QList<TaskMetric> selected;
    taskbarRows->setEnabled(monitor->isChecked());
    taskbarPosition->setEnabled(monitor->isChecked());
    for (qsizetype i = 0; i < metricButtons.size(); ++i)
    {
        metricButtons[i]->setEnabled(monitor->isChecked());
        if (metricButtons[i]->isChecked())
            selected.append(taskMetricOptions[i].id);
    }
    if (monitorChanged)
        monitorChanged(monitor->isChecked(), selected, TaskbarRows(taskbarRows->currentData().toInt()),
                       TaskbarPosition(taskbarPosition->currentData().toInt()));
}
void SettingsPage::restore()
{
    applyMonitorSettings();
    updateTheme();
    for (int i = 0; i < 2; ++i)
        applyShortcut(i, sequences[i], false);
}
void SettingsPage::updateTheme()
{
    const int mode = theme->currentIndex();
    PanelStyle::setTheme(mode == 1 || (mode == 2 && qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark));
    refreshTheme();
}
SettingsPage::~SettingsPage()
{
    for (int id : registrations)
        if (id)
            UnregisterHotKey(reinterpret_cast<HWND>(window), id);
    dismissCountdown();
}
void SettingsPage::applyShortcut(int i, const QKeySequence &candidate, bool save)
{
    const HWND h = reinterpret_cast<HWND>(window);
    int old = registrations[i];
    if (save && old && candidate == sequences[i])
        return;
    int next = 0;
    QString error;
    if (!candidate.isEmpty())
    {
        auto combo = candidate[0];
        auto mods = combo.keyboardModifiers();
        int key = combo.key();
        UINT vk = 0;
        if ((key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9))
            vk = key;
        const bool fn = key >= Qt::Key_F1 && key <= Qt::Key_F24;
        if (fn)
            vk = VK_F1 + key - Qt::Key_F1;
        UINT flags = 0;
        if (mods & Qt::ControlModifier)
            flags |= MOD_CONTROL;
        if (mods & Qt::AltModifier)
            flags |= MOD_ALT;
        if (mods & Qt::ShiftModifier)
            flags |= MOD_SHIFT;
        if (mods & Qt::MetaModifier)
            flags |= MOD_WIN;
        next = old == i + 1 ? i + 11 : i + 1;
        if (!vk || (!fn && !(flags & (MOD_CONTROL | MOD_ALT | MOD_WIN))))
            error = "请使用 Ctrl、Alt 或 Win 搭配字母或数字，也可使用功能键。";
        else if ((registrations[1 - i] && candidate == sequences[1 - i]) ||
                 !RegisterHotKey(h, next, flags | MOD_NOREPEAT, vk))
            error = "快捷键 " + candidate.toString() + " 已被占用，请换一个。";
    }
    if (!error.isEmpty())
    {
        showShortcut(i);
        keyStatus->setText(error);
        return;
    }
    if (old)
        UnregisterHotKey(h, old);
    registrations[i] = next;
    sequences[i] = candidate;
    showShortcut(i);
    if (save)
    {
        cfg.setValue(shortcutKey(i), candidate.toString(QKeySequence::PortableText));
        keyStatus->setText(candidate.isEmpty() ? "已停用此快捷键" : "快捷键已生效");
    }
    refreshBadges();
}
QString SettingsPage::shortcutText(int action) const
{
    return registrations.at(action - 1) ? sequences.at(action - 1).toString(QKeySequence::NativeText) : QString{};
}
int SettingsPage::actionForRegistration(int id) const
{
    for (int i = 0; i < 2; ++i)
        if (id && registrations[i] == id)
            return i + 1;
    return 0;
}
void SettingsPage::showShortcut(int i)
{
    editors[i]->setText(sequences[i].isEmpty() ? QStringLiteral("设置快捷键") :
                        sequences[i].toString(QKeySequence::NativeText));
}
void SettingsPage::finishShortcutEdit()
{
    if (listening < 0)
        return;
    editors[listening]->setChecked(false);
    showShortcut(listening);
    listening = -1;
    keyStatus->setText("点击快捷键即可修改。");
}
bool SettingsPage::captureRegisteredShortcut(int action)
{
    if (listening < 0)
        return false;
    int i = listening;
    finishShortcutEdit();
    applyShortcut(i, sequences.at(action - 1), true);
    return true;
}
bool SettingsPage::eventFilter(QObject *target, QEvent *event)
{
    if (listening < 0 || target != editors[listening])
        return false;
    if (event->type() == QEvent::FocusOut || event->type() == QEvent::Hide)
        finishShortcutEdit();
    if (event->type() == QEvent::ShortcutOverride)
    {
        event->accept();
        return true;
    }
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)
        return false;
    auto *key = static_cast<QKeyEvent *>(event);
    if (key->key() >= Qt::Key_Shift && key->key() <= Qt::Key_Alt)
    {
        const auto mods = QGuiApplication::keyboardModifiers();
        QStringList parts;
        if (mods & Qt::ControlModifier)
            parts << "Ctrl";
        if (mods & Qt::AltModifier)
            parts << "Alt";
        if (mods & Qt::ShiftModifier)
            parts << "Shift";
        if (mods & Qt::MetaModifier)
            parts << "Win";
        editors[listening]->setText(parts.isEmpty() ? QStringLiteral("请按组合键…") : parts.join('+') + "+…");
        return true;
    }
    if (event->type() == QEvent::KeyRelease)
        return false;
    if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab)
        return false;
    if (key->isAutoRepeat() || key->key() == Qt::Key_unknown)
        return true;
    int i = listening;
    finishShortcutEdit();
    if (key->key() != Qt::Key_Escape)
        applyShortcut(i, QKeySequence(key->keyCombination()), true);
    return true;
}
QDateTime SettingsPage::nextDaily(const QDateTime &now, QTime time)
{
    QDateTime due(now.date(), time, now.timeZone());
    if (due <= now)
        due = QDateTime(now.date().addDays(1), time, now.timeZone());
    return due;
}
void SettingsPage::armSchedule()
{
    const auto now = QDateTime::currentDateTime();
    auto raw = when->dateTime();
    auto time = QTime(raw.time().hour(), raw.time().minute());
    const bool daily = repeat->currentIndex() == 1;
    auto due = daily ? nextDaily(now, time) : QDateTime(raw.date(), time, now.timeZone());
    if (!due.isValid() || due <= now)
    {
        scheduleMessage = "请选择未来的关机时间";
        updateScheduleView();
        return;
    }
    dismissCountdown();
    cfg.setValue("power/next", due);
    cfg.setValue("power/daily", daily);
    cfg.setValue("power/direct", shutdownMode->currentData().toBool());
    cfg.setValue("power/time", time);
    cfg.setValue("power/enabled", true);
    scheduleMessage.clear();
    updateScheduleView();
}
void SettingsPage::updateScheduleView()
{
    bool on = cfg.value("power/enabled", false).toBool();
    arm->setText(on ? "更新计划" : "启用计划");
    cancel->setEnabled(on || warning);
    QString next = on ? QString("%1 · %2 · 下次 %3")
                            .arg(cfg.value("power/daily").toBool() ? "每天" : "仅一次",
                                 cfg.value("power/direct", false).toBool() ? "直接关闭" : "提醒关闭",
                                 cfg.value("power/next").toDateTime().toString("yyyy-MM-dd HH:mm"))
                      : "计划未启用";
    powerStatus->setText((scheduleMessage.isEmpty() ? QString() : scheduleMessage + "\n") + next +
                         "。工具在托盘运行时生效。");
}
void SettingsPage::report(QString text)
{
    scheduleMessage = text;
    updateScheduleView();
    notify(text);
}
void SettingsPage::dismissCountdown()
{
    if (warning)
    {
        auto *box = warning.data();
        warning.clear();
        box->hide();
        box->deleteLater();
    }
}
void SettingsPage::tick(QDateTime now)
{
    if (warning)
    {
        qint64 secs = now.secsTo(warningEnds);
        if (busy() || secs < -60)
        {
            dismissCountdown();
            report("已跳过本次关机");
            return;
        }
        if (secs <= 0)
        {
            dismissCountdown();
            updateScheduleView();
            powerOff();
            return;
        }
        warning->setText(QString("%1 秒后关机，请保存正在编辑的文件。").arg(secs));
        return;
    }
    if (!cfg.value("power/enabled", false).toBool())
        return;
    auto due = cfg.value("power/next").toDateTime();
    if (!due.isValid() || now < due)
        return;
    if (cfg.value("power/daily").toBool())
        cfg.setValue("power/next", nextDaily(now, cfg.value("power/time", due.time()).toTime()));
    else
        cfg.setValue("power/enabled", false);
    cfg.sync();
    if (busy() || due.secsTo(now) >= 60)
    {
        report(busy() ? "录制或截图进行中，已跳过本次关机" : "关机时间已过，已跳过本次");
        return;
    }
    if (cfg.value("power/direct", false).toBool())
    {
        updateScheduleView();
        powerOff();
        return;
    }
    warningEnds = now.addSecs(60);
    auto *box = new QMessageBox(QMessageBox::Information, "定时关机", "60 秒后关机，请保存正在编辑的文件。",
                                QMessageBox::Cancel);
    warning = box;
    PanelStyle::styleDialog(*box);
    box->setWindowFlag(Qt::WindowStaysOnTopHint);
    box->button(QMessageBox::Cancel)->setText("取消本次关机");
    connect(box, &QDialog::finished, this, [this, box] {
        if (warning == box)
        {
            warning.clear();
            box->deleteLater();
            report("已取消本次关机");
        }
    });
    box->show();
    updateScheduleView();
}
