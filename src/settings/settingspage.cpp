#include "settingspage.h"
#include "ui/actionscene.h"
#include "ui/panelstyle.h"
#include <QFontDatabase>
#include <optional>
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

bool hasStartupLauncher(const QString &command)
{
    const QString trimmed = command.trimmed();
    const auto closingQuote = trimmed.indexOf('"', 1);
    const auto path = trimmed.startsWith('"') && closingQuote > 1
        ? trimmed.mid(1, closingQuote - 1) : trimmed.section(" --startup", 0, 0);
    return QFileInfo(path).isFile();
}
QVBoxLayout *section(QBoxLayout *parent, QString name)
{
    auto *frame = PanelStyle::surfaceCard();
    auto *box = new QVBoxLayout(frame);
    box->setContentsMargins(20, 18, 20, 18);
    box->setSpacing(12);
    auto *heading = new QLabel(name);
    heading->setObjectName("section");
    heading->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    box->addWidget(heading);
    parent->addWidget(frame);
    return box;
}
QHBoxLayout *line(QVBoxLayout *box)
{
    auto *r = new QHBoxLayout;
    r->setSpacing(PanelStyle::controlGap);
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
struct ShortcutOption
{
    const char *label;
    const char *key;
    const char *defaultSequence;
};
constexpr std::array<ShortcutOption, SettingsPage::ShortcutCount> shortcutOptions{{
    {"区域截图", "keys/capture", "Ctrl+Alt+A"},
    {"开始 / 停止录屏", "keys/record", "Ctrl+Alt+R"},
    {"置顶其它应用", "keys/pinWindow", "Ctrl+Alt+T"},
    {"颜色拾取", "keys/pickColor", "Ctrl+Alt+C"},
}};
QString themeSetting(PanelStyle::Theme theme, const char *suffix)
{
    return QStringLiteral("ui/") + PanelStyle::themeKey(theme) + QString::fromLatin1(suffix);
}

class AppearanceOption final : public QRadioButton
{
    const std::optional<PanelStyle::Theme> previewTheme;

    void paintPreview(QPainter &p, const QRectF &box) const
    {
        const bool jigui = *previewTheme == PanelStyle::Theme::Jigui;
        const bool dark = PanelStyle::darkTheme() || jigui;
        const PanelStyle::ThemeTokens &t = PanelStyle::tokensFor(*previewTheme, dark, PanelStyle::softGlow());
        p.save();
        QPainterPath clip;
        clip.addRoundedRect(box,9,9);
        p.setClipPath(clip);
        if (*previewTheme == PanelStyle::Theme::Qinglan)
        {
            const auto &art = PanelStyle::landscape(dark);
            p.drawPixmap(box,art,QRectF(0,0,art.width()*.58,art.height()));
        }
        else
        {
            p.translate(box.topLeft());
            p.scale(box.width()/150, box.height()/92);
            p.fillRect(QRectF(0,0,150,92),t.frameBottom);
            p.setPen(Qt::NoPen);
            for (int i=0; i<5; ++i)
            {
                QPainterPath wave;
                wave.lineTo(150,0);
                wave.lineTo(150,21+14*i);
                wave.cubicTo(93,7+9*i,80,70+9*i,0,47+9*i);
                p.setOpacity(.77-i*.13);
                p.fillPath(wave,t.accentFrom);
            }
            p.setOpacity(1);
            p.setBrush(t.accentInk);
            p.drawEllipse(QPoint(106,26),10,10);
        }
        p.restore();
    }

  public:
    explicit AppearanceOption(const QString &name, std::optional<PanelStyle::Theme> theme = std::nullopt)
        : QRadioButton(name), previewTheme(theme)
    {
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setProperty("deskHoverDelegated", true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        return {previewTheme ? 52 : fontMetrics().horizontalAdvance(text()) + 42, qMax(44, fontMetrics().height() + (previewTheme ? 105 : 20))};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

  protected:
    bool hitButton(const QPoint &point) const override { return rect().contains(point); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const auto colors = palette();
        const QColor accent = colors.color(QPalette::Link);
        const QRectF box = QRectF(rect()).adjusted(2, 2, -2, -2);
        const bool keyboardFocus = hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange);
        p.setPen(Qt::NoPen);
        p.setBrush(colors.color(isChecked() || isDown() || keyboardFocus ? QPalette::Midlight
                                 : underMouse() ? QPalette::AlternateBase : QPalette::Base));
        p.drawRoundedRect(box, 10, 10);

        const bool thumbnail = previewTheme.has_value();
        if (thumbnail)
            paintPreview(p, QRectF(6, 6, width() - 12, 82));
        const QRectF label = thumbnail ? QRectF(0,90,width(),height()-94)
                                       : QRectF(rect()).adjusted(32,0,-8,0);
        if (thumbnail && isChecked())
        {
            p.setBrush(accent);
            p.drawEllipse(QPoint(width()-22,22),10,10);
            PanelStyle::icon(PanelStyle::Glyph::Check,false,colors.color(QPalette::Base))
                .paint(&p,QRect(width()-30,14,16,16));
        }
        const QPointF mark(18,label.center().y());
        p.setPen(QPen(isChecked() ? accent : colors.color(QPalette::PlaceholderText), 1.35));
        p.setBrush(Qt::NoBrush);
        if (!thumbnail)
            p.drawEllipse(mark, 6, 6);
        if (!thumbnail && isChecked())
        {
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawEllipse(mark, 3, 3);
        }
        QFont caption = font();
        if (isChecked() || keyboardFocus)
            caption.setWeight(QFont::DemiBold);
        p.setFont(caption);
        p.setPen(colors.color(QPalette::Text));
        p.drawText(label, thumbnail ? Qt::AlignCenter : Qt::AlignLeft | Qt::AlignVCenter, text());

    }
};
} // namespace
SettingsPage::SettingsPage(QVBoxLayout *layout, QVBoxLayout *healthLayout, QSettings &settings, WId handle, QObject *parent,
                           std::function<void()> themeChanged, std::function<void()> keysChanged,
                           std::function<bool()> recording, std::function<void(QString)> notification,
                           QString startupKey, std::function<void()> surfacesChanged)
    : QObject(parent), cfg(settings), window(handle), refreshTheme(std::move(themeChanged)),
      refreshBadges(std::move(keysChanged)), refreshSurfaces(surfacesChanged ? std::move(surfacesChanged) : refreshTheme),
      busy(std::move(recording)), notify(std::move(notification))
{
    auto *themes = section(layout, "主题样式");
    auto *appearance = section(layout, "外观与启动");
    appearanceCards = {themes->parentWidget(),appearance->parentWidget()};
    auto *styles = new QGridLayout;
    styles->setContentsMargins(0, 0, 0, 0);
    styles->setSpacing(PanelStyle::controlGap);
    themes->addLayout(styles);
    themeStyle = new QButtonGroup(this);
    int themeIndex = 0;
    for (const auto &[theme, name] : {std::pair{PanelStyle::Theme::Classic, "经典"},
                                     std::pair{PanelStyle::Theme::Qinglan, "晴岚"},
                                     std::pair{PanelStyle::Theme::Jigui, "极轨"},
                                     std::pair{PanelStyle::Theme::Moyu, "墨玉"},
                                     std::pair{PanelStyle::Theme::Chenxi, "晨曦"}})
    {
        auto *option = new AppearanceOption(QString::fromUtf8(name), theme);
        themeStyle->addButton(option, int(theme));
        styles->addWidget(option, 0, themeIndex);
        ++themeIndex;
    }
    for (int column = 0; column < themeIndex; ++column)
        styles->setColumnStretch(column, 1);
    const auto savedTheme = PanelStyle::themeFromKey(cfg.value("ui/themeStyle").toString());
    themeStyle->button(int(savedTheme))->setChecked(true);

    auto options = [&](const QString &label, const QStringList &names, QButtonGroup *&group, int selection) {
        auto *container = new QWidget;
        auto *box = new QVBoxLayout(container);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(PanelStyle::textGap);
        box->addWidget(new QLabel(label));
        auto *buttons = line(box);
        group = new QButtonGroup(this);
        for (int id = 0; id < names.size(); ++id)
        {
            auto *choice = new AppearanceOption(names[id]);
            group->addButton(choice, id);
            buttons->addWidget(choice, 1);
        }
        group->button(selection)->setChecked(true);
        appearance->addWidget(container);
        return container;
    };
    colorOptions = options("颜色模式", {"浅色", "深色", "跟随系统"}, colorMode,
                           qBound(0, cfg.value("ui/theme", 0).toInt(), 2));
    glowOptions = options("辉光强度", {"标准辉光", "柔和辉光"}, glowMode, cfg.value("ui/jiguiSoftGlow", false).toBool());
    colorOptions->setVisible(savedTheme != PanelStyle::Theme::Jigui);
    glowOptions->setVisible(savedTheme == PanelStyle::Theme::Jigui);

    auto *transparency = new QGridLayout;
    transparency->setContentsMargins(0, 0, 0, 0);
    transparency->setSpacing(PanelStyle::controlGap);
    transparency->setColumnStretch(1, 1);
    appearance->addLayout(transparency);
    auto addTransparency = [&](int row, const QString &name, const char *suffix, QLabel *&valueLabel) {
        auto *label = new QLabel(name);
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setRange(0, 100);
        slider->setPageStep(10);
        slider->setAccessibleName(name);
        label->setBuddy(slider);
        valueLabel = new QLabel;
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        valueLabel->setMinimumWidth(valueLabel->fontMetrics().horizontalAdvance("100%"));
        transparency->addWidget(label, row, 0);
        transparency->addWidget(slider, row, 1);
        transparency->addWidget(valueLabel, row, 2);
        connect(slider, &QSlider::valueChanged, this, [this, suffix](int value) {
            const auto theme = PanelStyle::Theme(themeStyle->checkedId());
            cfg.setValue(themeSetting(theme, suffix), value);
            applyTransparency();
            refreshSurfaces();
        });
        return slider;
    };
    backgroundTransparency = addTransparency(0, "整体背景透明度", "BackgroundTransparency", backgroundTransparencyValue);
    cardTransparency = addTransparency(1, "卡片透明度", "CardTransparency", cardTransparencyValue);

    opacityLabel = new QLabel("窗口边框不透明度");
    opacity = new QSlider(Qt::Horizontal);
    opacityLabel->setBuddy(opacity);
    opacity->setAccessibleName(opacityLabel->text());
    opacityValue = new QLabel;
    opacityValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opacityValue->setMinimumWidth(opacityValue->fontMetrics().horizontalAdvance("100%"));
    transparency->addWidget(opacityLabel, 2, 0);
    transparency->addWidget(opacity, 2, 1);
    transparency->addWidget(opacityValue, 2, 2);
    connect(opacity, &QSlider::valueChanged, this, [this](int value) {
        cfg.setValue(themeSetting(PanelStyle::Theme(themeStyle->checkedId()), "Opacity"), value);
        opacityValue->setText(QString::number(value) + '%');
        PanelStyle::setThemeOpacity(value);
        opacity->window()->update();
    });
    auto *fontRow = line(appearance);
    auto *fontLabel = new QLabel("界面字体");
    auto *fontChoice = PanelStyle::choiceBox();
    fontLabel->setBuddy(fontChoice);
    fontChoice->setAccessibleName(fontLabel->text());
    fontChoice->setMinimumContentsLength(12);
    fontChoice->addItem("默认字体", QString{});
    for (const auto &family : QFontDatabase::families())
        if (!QFontDatabase::isPrivateFamily(family))
            fontChoice->addItem(family, family);
    fontChoice->setCurrentIndex(qMax(0, fontChoice->findData(cfg.value(PanelStyle::interfaceFontKey).toString())));
    connect(fontChoice, &QComboBox::currentIndexChanged, this, [this, fontChoice] {
        const auto family = fontChoice->currentData().toString();
        if (family.isEmpty())
            cfg.remove(PanelStyle::interfaceFontKey);
        else
            cfg.setValue(PanelStyle::interfaceFontKey, family);
        qApp->setFont(PanelStyle::interfaceFont(family));
        // Reapply the stylesheets so styled widgets resolve their fonts again.
        refreshTheme();
    });
    fontRow->addWidget(fontLabel);
    fontRow->addWidget(fontChoice, 1);
    auto *edge = line(appearance);
    edge->addWidget(new QLabel("鼠标移到屏幕顶部时显示悬线"));
    edge->addStretch();
    skylineToggle = PanelStyle::toggle("顶部悬线");
    skylineToggle->setChecked(cfg.value("skyline/enabled", true).toBool());
    edge->addWidget(skylineToggle);
    connect(skylineToggle, &QCheckBox::toggled, this, [this](bool enabled) {
        cfg.setValue("skyline/enabled", enabled);
    });
    auto *login = line(appearance);
    login->addWidget(new QLabel("登录 Windows 时启动"));
    login->addStretch();
    startup = PanelStyle::toggle("开机自启动");
    login->addWidget(startup);
    if (startupKey.isEmpty())
        startupKey = runKey;
    QSettings run(startupKey, QSettings::NativeFormat);
    startup->setChecked(run.contains(runName));
    if (startup->isChecked() && !qEnvironmentVariableIsEmpty("DESKTOOLS_LAUNCHER_PATH") &&
        !hasStartupLauncher(run.value(runName).toString()))
    {
        run.setValue(runName, startupCommand());
        run.sync();
    }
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
    connect(themeStyle, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (!checked)
            return;
        cfg.setValue("ui/themeStyle", PanelStyle::themeKey(PanelStyle::Theme(id)));
        updateTheme();
    });
    connect(colorMode, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (!checked)
            return;
        cfg.setValue("ui/theme", id);
        updateTheme();
    });
    connect(glowMode, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (!checked)
            return;
        cfg.setValue("ui/jiguiSoftGlow", id == 1);
        updateTheme();
    });
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (colorMode->checkedId() == 2 && themeStyle->checkedId() != int(PanelStyle::Theme::Jigui))
            updateTheme();
    });
    auto *keys = section(layout, "全局快捷键");
    shortcutCard = keys->parentWidget();
    auto *shortcutGrid = new QGridLayout;
    shortcutGrid->setSpacing(PanelStyle::controlGap);
    shortcutGrid->setColumnStretch(1, 1);
    keys->addLayout(shortcutGrid);
    for (int i = 0; i < ShortcutCount; ++i)
    {
        const auto &option = shortcutOptions[i];
        const QString label = QString::fromUtf8(option.label);
        shortcutGrid->addWidget(new QLabel(label), i, 0);
        auto *edit = new QPushButton;
        editors[i] = edit;
        edit->setObjectName("shortcutEditor");
        edit->setCheckable(true);
        edit->setCursor(Qt::PointingHandCursor);
        edit->setAccessibleName(label + "快捷键");
        edit->setProperty("deskAllowTooltip", true);
        edit->installEventFilter(this);
        shortcutGrid->addWidget(edit, i, 1);
        auto *clear = new QPushButton("×");
        clear->setObjectName("clearShortcut");
        clear->setFixedWidth(32);
        clear->setAccessibleName("清除" + label + "快捷键");
        clear->setToolTip(clear->accessibleName());
        clear->setProperty("deskAllowTooltip", true);
        clear->setCursor(Qt::PointingHandCursor);
        shortcutGrid->addWidget(clear, i, 2);
        sequences[i] = QKeySequence::fromString(
            cfg.value(option.key, QString::fromLatin1(option.defaultSequence)).toString(),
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
    connect(&shortcutRetry, &QTimer::timeout, this, [this] {
        if (listening >= 0)
            return;
        const auto attempts = unavailableShortcuts;
        for (int index : attempts)
            applyShortcut(index, sequences[index], false);
    });
    auto *power = section(healthLayout, "定时关机");
    auto *controls = PanelStyle::adaptiveRow(*power, 460, PanelStyle::controlGap);
    auto *choices = new QHBoxLayout;
    choices->setSpacing(PanelStyle::controlGap);
    controls->addLayout(choices);
    repeat = PanelStyle::choiceBox();
    repeat->setAccessibleName("关机频率");
    repeat->setMinimumWidth(104);
    repeat->addItems({"仅一次", "每天"});
    choices->addWidget(repeat);
    shutdownMode = PanelStyle::choiceBox();
    shutdownMode->setAccessibleName("关机方式");
    shutdownMode->setMinimumWidth(112);
    shutdownMode->addItem("直接关闭", true);
    shutdownMode->addItem("提醒关闭", false);
    shutdownMode->setCurrentIndex(shutdownMode->findData(cfg.value("power/direct", false).toBool()));
    shutdownMode->setToolTip("直接关闭会在到点时关机；提醒关闭会先显示可取消的 60 秒倒计时。");
    choices->addWidget(shutdownMode);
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
        cfg.sync();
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
    monitorCard = monitorBox->parentWidget();
    auto *monitorRow = line(monitorBox);
    monitorRow->addWidget(new QLabel("启用系统信息"), 1);
    monitor = PanelStyle::toggle("启用系统信息");
    monitorRow->addWidget(monitor);
    monitor->setChecked(cfg.value("monitor/enabled", true).toBool());
    auto *monitorFields = PanelStyle::adaptiveRow(*monitorBox, 420, PanelStyle::controlGap);
    auto addChoice = [this, monitorFields](const QString &title, const QString &key,
                                        std::initializer_list<std::pair<QString, int>> options) {
        auto *label = new QLabel(title);
        auto *choice = PanelStyle::choiceBox();
        label->setBuddy(choice);
        choice->setAccessibleName(title);
        for (const auto &[text, value] : options)
            choice->addItem(text, value);
        choice->setMinimumWidth(96);
        choice->setCurrentIndex(qMax(0, choice->findData(cfg.value(key, 0).toInt())));
        auto *row = new QHBoxLayout;
        row->setSpacing(PanelStyle::controlGap);
        monitorFields->addLayout(row, 1);
        row->addWidget(label, 1);
        row->addWidget(choice);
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
    auto *items = PanelStyle::adaptiveRow(*monitorBox, 430, PanelStyle::controlGap);
    items->addWidget(new QLabel("任务栏显示"));
    auto *metricChoices = new QHBoxLayout;
    metricChoices->setSpacing(PanelStyle::controlGap);
    items->addLayout(metricChoices, 1);
    for (const auto &option : taskMetricOptions)
    {
        auto *chip = new QPushButton(QString::fromUtf8(option.label));
        chip->setAccessibleName("任务栏显示" + chip->text());
        chip->setCheckable(true);
        chip->setCursor(Qt::PointingHandCursor);
        const QString key = QStringLiteral("monitor/taskbar/") + option.key;
        chip->setChecked(cfg.value(key, option.enabledByDefault).toBool());
        metricChoices->addWidget(chip);
        metricButtons.append(chip);
        connect(chip, &QPushButton::toggled, this, [this, key](bool on) {
            cfg.setValue(key, on);
            applyMonitorSettings();
        });
    }
    metricChoices->addStretch();
    connect(monitor, &QCheckBox::toggled, this, [this](bool on) {
        cfg.setValue("monitor/enabled", on);
        applyMonitorSettings();
    });
}
void SettingsPage::addNavigation(QVBoxLayout &layout, QWidget *memo, QWidget *updates)
{
    auto *tabs = PanelStyle::sectionTabs();
    tabs->setAccessibleName("设置分区");
    tabs->setExpanding(true);
    QList<QList<QWidget *>> sections;
    auto add = [&](const QString &name, const QList<QWidget *> &cards) {
        tabs->addTab(name);
        sections.append(cards);
    };
    add("外观与启动", appearanceCards);
    add("全局快捷键", {shortcutCard});
    add("备忘录锁定", {memo});
    add("系统信息", {monitorCard});
    add("版本更新", {updates});
    auto select = [sections](int index) {
        for (int i = 0; i < sections.size(); ++i)
            for (auto *card : sections[i])
                card->setVisible(i == index);
    };
    layout.insertWidget(0, tabs);
    connect(tabs, &QTabBar::currentChanged, this, select);
    select(0);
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
    for (int i = 0; i < ShortcutCount; ++i)
        applyShortcut(i, sequences[i], false);
    if (!unavailableShortcuts.isEmpty())
        shortcutRetry.start(1000);

    const auto now = QDateTime::currentDateTime();
    const auto due = cfg.value("power/next").toDateTime();
    if (cfg.value("power/enabled", false).toBool() && (!due.isValid() || due < now))
    {
        advanceShutdownPlan(now, due);
        scheduleMessage = due.isValid() ? "关机时间已过，已跳过本次" : "关机计划的时间无效，已跳过本次";
        updateScheduleView();
    }
}
void SettingsPage::updateTheme()
{
    const int mode = colorMode->checkedId();
    const auto theme = PanelStyle::Theme(themeStyle->checkedId());
    const bool jigui = theme == PanelStyle::Theme::Jigui;
    colorOptions->setVisible(!jigui);
    glowOptions->setVisible(jigui);
    const bool showFrameOpacity = theme != PanelStyle::Theme::Classic;
    opacityLabel->setVisible(showFrameOpacity);
    opacity->setVisible(showFrameOpacity);
    opacityValue->setVisible(showFrameOpacity);
    if (showFrameOpacity)
    {
        const QSignalBlocker lock(opacity);
        opacity->setRange(jigui ? 75 : 65, 100);
        opacity->setValue(cfg.value(themeSetting(theme, "Opacity"), jigui ? 88 : 84).toInt());
        opacityValue->setText(QString::number(opacity->value()) + '%');
        PanelStyle::setThemeOpacity(opacity->value());
    }
    else
        PanelStyle::setThemeOpacity(100);
    const QSignalBlocker blockBackground(backgroundTransparency), blockCards(cardTransparency);
    backgroundTransparency->setValue(cfg.value(themeSetting(theme, "BackgroundTransparency"), 0).toInt());
    cardTransparency->setValue(cfg.value(themeSetting(theme, "CardTransparency"), 0).toInt());
    applyTransparency();
    PanelStyle::setTheme(mode == 1 || (mode == 2 && qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark),
                         theme, glowMode->checkedId() == 1);
    refreshTheme();
}
void SettingsPage::applyTransparency()
{
    const int background = backgroundTransparency->value();
    const int cards = cardTransparency->value();
    backgroundTransparencyValue->setText(QString::number(background) + '%');
    cardTransparencyValue->setText(QString::number(cards) + '%');
    PanelStyle::setThemeTransparency(background, cards);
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
    const bool retrying = !save && unavailableShortcuts.contains(i);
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
        bool assigned = false;
        for (int other = 0; other < ShortcutCount; ++other)
            if (other != i && registrations[other] && candidate == sequences[other])
                assigned = true;
        if (!vk || (!fn && !(flags & (MOD_CONTROL | MOD_ALT | MOD_WIN))))
            error = "请使用 Ctrl、Alt 或 Win 搭配字母或数字，也可使用功能键。";
        else if (assigned || !RegisterHotKey(h, next, flags | MOD_NOREPEAT, vk))
        {
            if (!save && !assigned && GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED)
                unavailableShortcuts.insert(i);
            error = "快捷键 " + candidate.toString() + " 已被占用，请换一个。";
        }
    }
    if (!error.isEmpty())
    {
        if (!retrying)
        {
            showShortcut(i);
            keyStatus->setText(error);
        }
        return;
    }
    if (old)
        UnregisterHotKey(h, old);
    registrations[i] = next;
    sequences[i] = candidate;
    showShortcut(i);
    unavailableShortcuts.remove(i);
    if (unavailableShortcuts.isEmpty())
    {
        shortcutRetry.stop();
        if (retrying)
            keyStatus->setText("已恢复保存的快捷键。");
    }
    if (save)
    {
        cfg.setValue(shortcutOptions[i].key, candidate.toString(QKeySequence::PortableText));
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
    for (int i = 0; i < ShortcutCount; ++i)
        if (id && registrations[i] == id)
            return i + 1;
    return 0;
}
void SettingsPage::showShortcut(int i)
{
    const QString sequence = sequences[i].toString(QKeySequence::NativeText);
    editors[i]->setText(sequence.isEmpty() ? QStringLiteral("设置快捷键") : sequence);
    editors[i]->setToolTip(sequence.isEmpty() ? QStringLiteral("点击后按下新的组合键") : sequence);
    editors[i]->setAccessibleDescription(sequence);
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
    cfg.sync();
    scheduleMessage.clear();
    updateScheduleView();
}
void SettingsPage::advanceShutdownPlan(const QDateTime &now, const QDateTime &due)
{
    const auto time = cfg.value("power/time", due.time()).toTime();
    if (cfg.value("power/daily").toBool() && time.isValid())
        cfg.setValue("power/next", nextDaily(now, time));
    else
        cfg.setValue("power/enabled", false);
    cfg.sync();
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
    advanceShutdownPlan(now, due);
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
