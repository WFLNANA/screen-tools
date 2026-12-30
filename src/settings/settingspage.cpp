#include "settingspage.h"
#include "ui/glass.h"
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
using PanelStyle::Glyph;

QVBoxLayout *section(QBoxLayout *parent, const QString &name = {}, std::optional<Glyph> glyph = {})
{
    auto *frame = PanelStyle::surfaceCard();
    auto *box = new QVBoxLayout(frame);
    box->setContentsMargins(20, 13, 20, 13);
    box->setSpacing(10);
    if (glyph)
        box->addLayout(PanelStyle::sectionHeading(name, *glyph));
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
        // Show the real rail, panel colour and accents without decoding banner images.
        if (t.frosted)
        {
            const auto &map = PanelStyle::mist(dark);
            p.drawPixmap(box, map, map.rect());
        }
        else
        {
            QLinearGradient field(box.topLeft(), box.bottomRight());
            field.setColorAt(0, t.frameTop);
            field.setColorAt(1, t.tintA);
            p.fillRect(box, field);
        }
        p.setPen(Qt::NoPen);
        const qreal w = box.width(), h = box.height();
        p.translate(box.topLeft());
        p.fillRect(QRectF(0, 0, w * .27, h), t.rail);
        p.setBrush(t.accentFrom);
        p.drawRoundedRect(QRectF(3, 11, w * .27 - 6, 10), 3, 3);
        for (int i = 0; i < 3; ++i)
            p.fillRect(QRectF(5, 29 + 10 * i, w * .13, 2), t.railInk);
        p.setBrush(t.surface);
        p.drawRoundedRect(QRectF(w * .34, 39, w * .58, 31), 4, 4);
        QLinearGradient swatch(w * .34, 10, w * .92, 33);
        swatch.setColorAt(0, t.frosted ? QColor("#63e3e7") : t.accentFrom);
        swatch.setColorAt(1, t.accentTo);
        p.setBrush(swatch);
        p.drawRoundedRect(QRectF(w * .34, 10, w * .58, 23), 5, 5);
        p.fillRect(QRectF(w * .39, 47, w * .25, 3), t.link);
        p.fillRect(QRectF(w * .39, 56, w * .37, 2), t.scrollbar);
        p.restore();
    }

    void paintMode(QPainter &p, const QColor &ink)
    {
        const int start = (width() - fontMetrics().horizontalAdvance(text()) - 22) / 2;
        p.save();
        p.translate(start + 8, height() / 2);
        p.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        if (group()->id(this) == 2)
            PanelStyle::icon(Glyph::Device, false, ink).paint(&p, QRect(-9, -9, 18, 18));
        else if (group()->id(this) == 1)
        {
            QPainterPath moon;
            moon.addEllipse(QPointF(), 6, 6);
            QPainterPath shade;
            shade.addEllipse(QPointF(3, -3), 5.6, 5.6);
            p.drawPath(moon.subtracted(shade));
        }
        else
        {
            p.drawEllipse(QPointF(), 3.4, 3.4);
            for (int i = 0; i < 8; ++i)
            {
                p.drawLine(QLineF(0, 5.5, 0, 7));
                p.rotate(45);
            }
        }
        p.restore();
        p.setPen(ink);
        p.drawText(QRect(start + 22, 0, width() - start - 22, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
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
        const auto fm = fontMetrics();
        return previewTheme ? QSize(52, fm.height() + 98) : QSize(fm.horizontalAdvance(text()) + 42, fm.height() + 14);
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

  protected:
    bool hitButton(const QPoint &point) const override { return rect().contains(point); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const auto &t = PanelStyle::tokens();
        const bool focus = hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange);
        const bool selected = isChecked();
        QFont caption = font();
        if (selected)
            caption.setWeight(QFont::DemiBold);
        p.setFont(caption);
        if (!previewTheme)
        {
            p.setPen(QPen(focus ? t.link : selected ? t.divider : QColor(Qt::transparent), focus ? 2 : 1));
            p.setBrush(isDown() ? t.controlPressed : selected ? t.base : underMouse() ? t.controlHover : QColor(Qt::transparent));
            p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 7, 7);
            paintMode(p, selected ? t.link : t.text);
            return;
        }

        const QRectF preview(4, 4, width() - 8, 80);
        paintPreview(p, preview);
        if (selected || focus || underMouse())
        {
            p.setPen(QPen(selected || focus ? t.link : t.scrollbar, selected || focus ? 2 : 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(preview.adjusted(-3, -3, 3, 3), 12, 12);
        }
        if (selected)
        {
            const QPoint center(width() - 19, 69);
            p.setBrush(t.highlight);
            p.setPen(QPen(t.base, 1.5));
            p.drawEllipse(center, 10, 10);
            PanelStyle::icon(Glyph::Check, false, t.highlightedText).paint(&p, QRect(center - QPoint(8, 8), QSize(16, 16)));
        }
        p.setPen(selected ? t.link : t.text);
        p.drawText(QRect(0, 92, width(), height() - 92), Qt::AlignCenter, text());
        if (focus)
            p.fillRect(width() / 2 - 9, height() - 2, 18, 2, t.link);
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
    layout->setSpacing(PanelStyle::cardGap);
    auto *themes = section(layout);
    auto *header = PanelStyle::adaptiveRow(*themes, 414, 8);
    header->addLayout(PanelStyle::sectionHeading("主题外观", Glyph::Pipette), 1);
    auto *appearance = section(layout, "界面显示", Glyph::Device);
    auto *startupCard = section(layout);
    appearanceCards = {themes->parentWidget(), appearance->parentWidget(), startupCard->parentWidget()};
    auto *styles = new QGridLayout;
    styles->setContentsMargins(0, 0, 0, 0);
    styles->setSpacing(6);
    themes->addLayout(styles);
    themeStyle = new QButtonGroup(this);
    int themeIndex = 0;
    for (const auto &[theme, name] : {std::pair{PanelStyle::Theme::Frost, "冰雾磨砂"},
                                     std::pair{PanelStyle::Theme::Classic, "经典"},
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
    const auto savedTheme = PanelStyle::themeFromKey(
        cfg.value("ui/themeStyle", PanelStyle::themeKey(PanelStyle::defaultTheme)).toString());
    themeStyle->button(int(savedTheme))->setChecked(true);

    auto options = [&](const QString &label, const QStringList &names, QButtonGroup *&group, int selection) {
        auto *container = new QFrame;
        container->setObjectName("appearanceModes");
        container->setAccessibleName(label);
        auto *buttons = new QHBoxLayout(container);
        buttons->setContentsMargins(3, 3, 3, 3);
        buttons->setSpacing(2);
        group = new QButtonGroup(this);
        for (int id = 0; id < names.size(); ++id)
        {
            auto *choice = new AppearanceOption(names[id]);
            group->addButton(choice, id);
            buttons->addWidget(choice);
        }
        group->button(selection)->setChecked(true);
        header->addWidget(container);
        return container;
    };
    colorOptions = options("颜色模式", {"浅色", "深色", "跟随系统"}, colorMode,
                           qBound(0, cfg.value("ui/theme", 0).toInt(), 2));
    glowOptions = options("辉光强度", {"标准辉光", "柔和辉光"}, glowMode, cfg.value("ui/jiguiSoftGlow", false).toBool());
    colorOptions->setVisible(savedTheme != PanelStyle::Theme::Jigui);
    glowOptions->setVisible(savedTheme == PanelStyle::Theme::Jigui);

    auto *transparency = new QGridLayout;
    transparency->setContentsMargins(0, 0, 0, 0);
    transparency->setHorizontalSpacing(24);
    transparency->setVerticalSpacing(10);
    transparency->setColumnStretch(1, 1);
    appearance->addLayout(transparency);
    auto *surfaceRefresh = new QTimer(this);
    surfaceRefresh->setSingleShot(true);
    surfaceRefresh->setInterval(50);
    connect(surfaceRefresh, &QTimer::timeout, this, [this] { refreshSurfaces(); });
    auto addTransparency = [&](int row, const QString &name, const char *suffix, QLabel *&valueLabel) {
        auto *label = new QLabel(name);
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setObjectName("appearanceSlider");
        slider->setMinimumHeight(28);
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
        connect(slider, &QSlider::valueChanged, this, [this, slider, suffix, surfaceRefresh](int value) {
            const auto theme = PanelStyle::Theme(themeStyle->checkedId());
            cfg.setValue(themeSetting(theme, suffix), value);
            applyTransparency();
            // Coalesce pointer moves. Keyboard changes remain synchronous.
            if (slider->isSliderDown())
            {
                if (!surfaceRefresh->isActive())
                    surfaceRefresh->start();
            }
            else
            {
                surfaceRefresh->stop();
                refreshSurfaces();
            }
        });
        return slider;
    };
    backgroundTransparency = addTransparency(0, "整体背景透明度", "BackgroundTransparency", backgroundTransparencyValue);
    cardTransparency = addTransparency(1, "卡片透明度", "CardTransparency", cardTransparencyValue);

    opacityLabel = new QLabel("窗口边框不透明度");
    opacity = new QSlider(Qt::Horizontal);
    opacity->setObjectName("appearanceSlider");
    opacity->setMinimumHeight(28);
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
    appearance->addWidget(PanelStyle::sectionDivider());
    auto *fontRow = line(appearance);
    auto *fontLabel = new QLabel("界面字体");
    fontChoice = PanelStyle::choiceBox();
    fontLabel->setBuddy(fontChoice);
    fontChoice->setAccessibleName(fontLabel->text());
    fontChoice->setMinimumContentsLength(8);
    fontChoice->setMaximumWidth(280);
    fontChoice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    fontChoice->addItem("默认字体", QString{});
    const auto savedFont = cfg.value(PanelStyle::interfaceFontKey).toString();
    if (!savedFont.isEmpty() && QFontDatabase::hasFamily(savedFont))
    {
        fontChoice->addItem(savedFont, savedFont);
        fontChoice->setCurrentIndex(1);
    }
    fontChoice->installEventFilter(this);
    connect(fontChoice, &QComboBox::currentIndexChanged, this, [this] {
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
    fontRow->addStretch(1);
    fontRow->addWidget(fontChoice, 2);
    auto *login = line(startupCard);
    auto *loginText = new QVBoxLayout;
    loginText->setSpacing(4);
    loginText->addLayout(PanelStyle::sectionHeading("开机自启动", Glyph::Play));
    auto *hint = statusLabel(loginText);
    hint->setContentsMargins(28, 0, 0, 0);
    hint->setText("登录 Windows 后自动启动简助手并驻留托盘");
    login->addLayout(loginText, 1);
    startup = PanelStyle::toggle("开机自启动");
    startup->setProperty("deskFocusRing", true);
    startup->setAccessibleDescription(hint->text());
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
    auto *keys = section(layout, "全局快捷键", Glyph::Key);
    shortcutCard = keys->parentWidget();
    auto *shortcutGrid = new QGridLayout;
    shortcutGrid->setHorizontalSpacing(8);
    shortcutGrid->setVerticalSpacing(16);
    shortcutGrid->setColumnStretch(0, 1);
    keys->addLayout(shortcutGrid);
    for (int i = 0; i < ShortcutCount; ++i)
    {
        const auto &option = shortcutOptions[i];
        const QString label = QString::fromUtf8(option.label);
        shortcutGrid->addWidget(new QLabel(label), i, 0);
        auto *edit = new QPushButton;
        editors[i] = edit;
        edit->setObjectName("shortcutEditor");
        edit->setMinimumWidth(168);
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
    auto *power = section(healthLayout, "定时关机", Glyph::Timer);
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
    auto *monitorBox = section(layout, "系统信息", Glyph::Activity);
    monitorCard = monitorBox->parentWidget();
    auto *monitorRow = line(monitorBox);
    monitorRow->addWidget(new QLabel("启用系统信息"), 1);
    monitor = PanelStyle::toggle("启用系统信息");
    monitor->setProperty("deskFocusRing", true);
    monitorRow->addWidget(monitor);
    monitor->setChecked(cfg.value("monitor/enabled", true).toBool());
    monitorBox->addWidget(PanelStyle::sectionDivider());
    auto addChoice = [this, monitorBox](const QString &title, const QString &key,
                                        std::initializer_list<std::pair<QString, int>> options) {
        auto *label = new QLabel(title);
        auto *choice = PanelStyle::choiceBox();
        label->setBuddy(choice);
        choice->setAccessibleName(title);
        for (const auto &[text, value] : options)
            choice->addItem(text, value);
        choice->setMinimumWidth(168);
        choice->setCurrentIndex(qMax(0, choice->findData(cfg.value(key, 0).toInt())));
        auto *row = new QHBoxLayout;
        row->setSpacing(PanelStyle::controlGap);
        monitorBox->addLayout(row);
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
    items->addWidget(new QLabel("任务栏显示"), 1);
    auto *metricChoices = new QHBoxLayout;
    metricChoices->setSpacing(PanelStyle::controlGap);
    items->addLayout(metricChoices);
    for (const auto &option : taskMetricOptions)
    {
        auto *chip = new QPushButton(QString::fromUtf8(option.label));
        chip->setObjectName("metricChoice");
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

    connect(monitor, &QCheckBox::toggled, this, [this](bool on) {
        cfg.setValue("monitor/enabled", on);
        applyMonitorSettings();
    });
}
void SettingsPage::addNavigation(QVBoxLayout &layout, QWidget *memo, QWidget *updates)
{
    auto *tabs = PanelStyle::sectionTabs();
    tabs->setAccessibleName("设置分区");
    tabs->setObjectName("settingsTabs");
    tabs->setCursor(Qt::PointingHandCursor);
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
    if (target == fontChoice && event->type() == QEvent::Show)
    {
        // Listing all installed fonts is unnecessary on tray and quick launches.
        fontChoice->removeEventFilter(this);
        const auto selected = fontChoice->currentData().toString();
        QSignalBlocker block(fontChoice);
        fontChoice->clear();
        fontChoice->addItem("默认字体", QString{});
        for (const auto &family : QFontDatabase::families())
            if (!QFontDatabase::isPrivateFamily(family))
                fontChoice->addItem(family, family);
        fontChoice->setCurrentIndex(qMax(0, fontChoice->findData(selected)));
    }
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
