#include "ui/panelstyle.h"
#include "settings/settingspage.h"
#include <QFontDatabase>
#include <cstdio>
#include <cstdlib>
#include <windows.h>
static void check(bool ok, const char *msg)
{
    if (!ok)
    {
        fprintf(stderr, "FAIL %s\n", msg);
        std::exit(1);
    }
}
static QAbstractButton *button(QWidget &w, QString text)
{
    for (auto *b : w.findChildren<QAbstractButton *>())
        if (b->accessibleName() == text)
            return b;
    for (auto *b : w.findChildren<QAbstractButton *>())
        if (b->text() == text || b->accessibleName() == text)
            return b;
    check(false, "button");
    return nullptr;
}
template <class W> static W *named(QWidget &w, QString name)
{
    for (auto *c : w.findChildren<W *>())
        if (c->accessibleName() == name)
            return c;
    check(false, "named control");
    return nullptr;
}
static void clickAt(QWidget &widget, QPoint position)
{
    const QPoint global = widget.mapToGlobal(position);
    QWidget *hit = QApplication::widgetAt(global);
    if (hit != &widget && !widget.isAncestorOf(hit))
        qWarning() << widget.accessibleName() << global << widget.window()->geometry() << widget.screen()->availableGeometry() << hit;
    check(hit == &widget || widget.isAncestorOf(hit), "visible pointer target at control center");
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease})
    {
        QMouseEvent event(type, hit->mapFromGlobal(global), global, Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(hit, &event);
    }
}
static void clickButton(QWidget &host, QString name)
{
    auto *target = button(host, name);
    clickAt(*target, target->rect().center());
}
class PopupTrace final : public QObject
{
  public:
    QRect initial;
    bool shifted = false;
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        auto *w = static_cast<QWidget *>(obj);
        if (ev->type() == QEvent::Show && initial.isNull())
            initial = w->geometry();
        if (!initial.isNull() && (ev->type() == QEvent::Move || ev->type() == QEvent::Resize))
        {
            const QRect actual = w->geometry();
            if ((actual.topLeft() - initial.topLeft()).manhattanLength() > 2 ||
                qAbs(actual.width() - initial.width()) > 2 || qAbs(actual.height() - initial.height()) > 2)
                shifted = true;
        }
        return false;
    }
};

static void checkDesktopPopup(QWidget *popup, const QWidget &anchor, const QRect &work, bool upwards)
{
    check(popup && popup->isVisible(), "popup visible");
    const QRect bounds = popup->frameGeometry();
    const QRect field(anchor.mapToGlobal(QPoint()), anchor.size());
    const HWND hwnd = reinterpret_cast<HWND>(popup->winId());
    const bool squareShadow = (GetClassLongPtrW(hwnd, GCL_STYLE) & CS_DROPSHADOW) != 0;
    check(work.contains(bounds), "popup stays in monitor work area");
    check(upwards ? bounds.bottom() < field.top() : bounds.top() > field.bottom(), "popup opens on available side");
    check(!squareShadow, "no rectangular Windows class shadow on rounded popup");
    const auto img = popup->grab().toImage();
    for (const QPoint p : {QPoint(0,0), QPoint(img.width()-1,0), QPoint(0,img.height()-1),
                           QPoint(img.width()-1,img.height()-1)})
        check(img.pixelColor(p).alpha() == 0, "popup corner is transparent");
}

static void checkScreenEdges(QApplication &app)
{
    QWidget host(nullptr, Qt::FramelessWindowHint | Qt::Window);
    auto *row = new QHBoxLayout(&host);
    auto *time = new QDateTimeEdit;
    time->setDisplayFormat("yyyy-MM-dd HH:mm");
    PanelStyle::styleTimeEditor(time);
    row->addWidget(time);
    auto *choice = PanelStyle::choiceBox();
    choice->setMinimumWidth(112);
    choice->addItems({"仅一次", "每天"});
    row->addWidget(choice);
    host.setStyleSheet(PanelStyle::stylesheet());
    for (auto *screen : app.screens())
    {
        host.setScreen(screen);
        const auto work = screen->availableGeometry();
        for (const bool bottom : {false, true})
        {
            host.adjustSize();
            host.move(work.right() - host.width(), bottom ? work.bottom() - host.height() : work.top() + 2);
            host.show();
            app.processEvents();
            choice->showPopup();
            app.processEvents();
            checkDesktopPopup(choice->view()->window(), *choice, work, bottom);
            choice->hidePopup();
            app.processEvents();
            button(*time, "选择时间")->click();
            app.processEvents();
            auto *picker = QApplication::activePopupWidget();
            checkDesktopPopup(picker, *time, work, bottom);
            auto *confirm = button(*picker, "确定");
            check(picker->rect().contains(QRect(confirm->mapTo(picker, QPoint()), confirm->size())), "confirm entirely visible");
            button(*picker, "取消")->click();
            app.processEvents();
        }
        host.move(work.center() - host.rect().center());
        app.processEvents();
        button(*time, "选择时间")->click();
        app.processEvents();
        auto *picker = QApplication::activePopupWidget();
        check(picker && work.contains(picker->frameGeometry()), "center popup fits short work area");
        auto *scroll = picker->findChild<QScrollArea *>();
        check(scroll && scroll->horizontalScrollBar()->maximum() == 0, "calendar columns fit available width");
        if (work.height() < 570)
            check(scroll->verticalScrollBar()->maximum() > 0, "short work area scrolls calendar above actions");
        button(*picker, "取消")->click();
        app.processEvents();
    }
}

static void checkStartupRecovery()
{
    QTemporaryDir files;
    check(files.isValid(), "temporary startup settings");
    QSettings cfg(files.filePath("startup.ini"), QSettings::IniFormat);
    cfg.setValue("keys/capture", "Ctrl+Alt+F24");
    cfg.setValue("keys/record", "");
    cfg.setValue("keys/pinWindow", "");
    cfg.setValue("keys/pickColor", "");
    cfg.setValue("power/enabled", true);
    cfg.setValue("power/direct", true);
    cfg.setValue("power/daily", true);
    const auto missed = QDateTime::currentDateTime().addSecs(-5);
    cfg.setValue("power/next", missed);
    cfg.setValue("power/time", missed.time());

    const QString branch = "Software\\DeskTools.Test." + QUuid::createUuid().toString(QUuid::Id128);
    const QString path = "HKEY_CURRENT_USER\\" + branch;
    const auto cleanup = qScopeGuard([&] { RegDeleteTreeW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(branch.utf16())); });
    QSettings startup(path, QSettings::NativeFormat);
    const auto launcher = QStringLiteral("\"%1\" --startup")
        .arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
    startup.setValue("DeskTools.ScreenDesk", launcher);
    startup.sync();

    QWidget host;
    QWidget health;
    QWidget hotkeyOwner;
    const auto owner = reinterpret_cast<HWND>(hotkeyOwner.winId());
    check(RegisterHotKey(owner, 91, MOD_CONTROL | MOD_ALT, VK_F24), "simulate shortcut held by another app at login");
    const auto oldLauncher = qgetenv("DESKTOOLS_LAUNCHER_PATH");
    qputenv("DESKTOOLS_LAUNCHER_PATH", QFile::encodeName(files.filePath("alternate launcher.exe")));
    SettingsPage prefs(new QVBoxLayout(&host), new QVBoxLayout(&health), cfg, host.winId(), &host,
                       [] {}, [] {}, [] { return false; }, [](QString) {}, path);
    if (oldLauncher.isNull())
        qunsetenv("DESKTOOLS_LAUNCHER_PATH");
    else
        qputenv("DESKTOOLS_LAUNCHER_PATH", oldLauncher);
    startup.sync();
    const bool keptLauncher = startup.value("DeskTools.ScreenDesk").toString() == launcher;

    int shutdowns = 0;
    prefs.setPowerAction([&] { ++shutdowns; });
    prefs.restore();
    prefs.tick(QDateTime::currentDateTime());
    const bool skippedMissedShutdown = shutdowns == 0 && cfg.value("power/enabled").toBool() &&
        cfg.value("power/next").toDateTime().date() == missed.date().addDays(1);
    check(prefs.shortcutText(SettingsPage::CaptureShortcut).isEmpty(), "busy shortcut has no registration yet");
    UnregisterHotKey(owner, 91);
    QEventLoop wait;
    QTimer::singleShot(2200, &wait, &QEventLoop::quit);
    wait.exec();
    const bool restoredShortcut = prefs.shortcutText(SettingsPage::CaptureShortcut) == "Ctrl+Alt+F24" &&
        prefs.actionForRegistration(SettingsPage::CaptureShortcut) == SettingsPage::CaptureShortcut;
    if (skippedMissedShutdown)
    {
        const auto next = cfg.value("power/next").toDateTime();
        prefs.tick(next.addSecs(-1));
        check(shutdowns == 0, "the next shutdown stays armed until its scheduled time");
        prefs.tick(next);
        check(shutdowns == 1, "the next daily shutdown still runs on schedule");
    }
    if (!keptLauncher)
        fputs("FAIL: opening another build changed the saved startup launcher\n", stderr);
    if (!skippedMissedShutdown)
        fputs("FAIL: an overdue shutdown fired when the app started\n", stderr);
    if (!restoredShortcut)
        fputs("FAIL: saved global shortcut did not recover after the other app released it\n", stderr);
    check(keptLauncher && skippedMissedShutdown && restoredShortcut, "startup recovery");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    check(PanelStyle::theme() == PanelStyle::Theme::Frost && PanelStyle::tokens().frosted,
          "initial theme and tokens use frosted glass");
    PanelStyle::setTheme(false);
    check(PanelStyle::theme() == PanelStyle::Theme::Frost, "implicit theme uses frosted glass");
    checkStartupRecovery();
    checkScreenEdges(app);
    const QString customFamily = "Georgia";
    check(QFontDatabase::hasFamily(customFamily), "Windows test font installed");
    const QFont defaultFont = PanelStyle::interfaceFont();
    check(PanelStyle::interfaceFont("Missing DeskTools Test Font") == defaultFont, "missing font falls back to default");
    QTemporaryDir files;
    check(files.isValid(), "temporary settings");
    QSettings cfg(files.filePath("settings.ini"), QSettings::IniFormat);
    cfg.setValue("keys/capture", "Ctrl+Alt+F21");
    cfg.setValue("keys/record", "Ctrl+Alt+F22");
    cfg.setValue("keys/pinWindow", "Ctrl+Alt+F16");
    cfg.setValue("keys/pickColor", "Ctrl+Alt+F17");
    const QString branch = "Software\\DeskTools.Test." + QUuid::createUuid().toString(QUuid::Id128);
    const QString path = "HKEY_CURRENT_USER\\" + branch;
    QSettings startup(path, QSettings::NativeFormat);
    auto cleanup = qScopeGuard([&] { RegDeleteTreeW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(branch.utf16())); });
    for (int pass = 0; pass < 3; ++pass)
    {
        cfg.sync();
        const QSettings saved(cfg.fileName(), QSettings::IniFormat);
        app.setFont(PanelStyle::interfaceFont(saved.value(PanelStyle::interfaceFontKey).toString()));
        QWidget host;
        // This fixture mounts every settings section together. Give the native
        // window the same column width as the app and keep pointer targets exposed.
        host.resize(850, 860);
        host.move(30, 25);
        host.setWindowFlag(Qt::WindowStaysOnTopHint);
        auto *pages = new QStackedLayout(&host);
        auto *settings = new QWidget;
        auto *health = new QWidget;
        pages->addWidget(settings);
        pages->addWidget(health);
        auto handle = host.winId();
        bool busy = false;
        int requests = 0;
        SettingsPage prefs(
            new QVBoxLayout(settings), new QVBoxLayout(health), cfg, handle, &host,
            [&] { host.setStyleSheet(PanelStyle::stylesheet()); }, [] {},
            [&] { return busy; }, [](QString) {}, path);
        prefs.setPowerAction([&] { ++requests; });
        TaskbarRows appliedRows = TaskbarRows::Automatic;
        TaskbarPosition appliedPosition = TaskbarPosition::Default;
        prefs.monitorChanged = [&](bool, QList<TaskMetric>, TaskbarRows rows, TaskbarPosition position) {
            appliedRows = rows;
            appliedPosition = position;
        };
        prefs.restore();
        host.show();
        app.processEvents();
        check(prefs.shortcutText(SettingsPage::PinShortcut) == "Ctrl+Alt+F16" &&
                  prefs.shortcutText(SettingsPage::ColorShortcut) == "Ctrl+Alt+F17" &&
                  prefs.actionForRegistration(SettingsPage::PinShortcut) == SettingsPage::PinShortcut &&
                  prefs.actionForRegistration(SettingsPage::ColorShortcut) == SettingsPage::ColorShortcut,
              "both desktop tool shortcuts register from their saved settings");
        auto *light = named<QRadioButton>(host, "浅色");
        auto *dark = named<QRadioButton>(host, "深色");
        auto *follow = named<QRadioButton>(host, "跟随系统");
        auto *classic = named<QRadioButton>(host, "经典");
        auto *frost = named<QRadioButton>(host, "冰雾磨砂");
        auto *qinglan = named<QRadioButton>(host, "晴岚");
        auto *jigui = named<QRadioButton>(host, "极轨");
        auto *standard = named<QRadioButton>(host, "标准辉光");
        auto *soft = named<QRadioButton>(host, "柔和辉光");
        auto *opacity = named<QSlider>(host, "窗口边框不透明度");
        auto *background = named<QSlider>(host, "整体背景透明度");
        auto *cards = named<QSlider>(host, "卡片透明度");
        auto *fonts = named<QComboBox>(host, "界面字体");
        auto *on = button(host, "开机自启动");
        auto *edit = button(host, "区域截图快捷键");
        auto *monitor = button(host, "启用系统信息");
        auto *gpu = button(host, "任务栏显示GPU");
        auto *rows = named<QComboBox>(host, "任务栏行数");
        auto *position = named<QComboBox>(host, "任务栏位置");
        auto *shutdownMode = named<QComboBox>(*health, "关机方式");
        if (pass == 2)
        {
            check(jigui->isChecked() && PanelStyle::theme() == PanelStyle::Theme::Jigui &&
                      PanelStyle::darkTheme() && PanelStyle::softGlow() && opacity->value() == 80,
                  "jigui theme, soft glow and window opacity restored");
            check(background->value() == 24 && cards->value() == 37 && qFuzzyCompare(PanelStyle::backgroundOpacity(), .76),
                  "independent jigui transparency values restored after restart");
            check(fonts->currentIndex() == 0 && !saved.contains(PanelStyle::interfaceFontKey) &&
                      edit->font().family() == defaultFont.family(),
                  "default font restored after restart");
            break;
        }
        if (pass == 1)
        {
            check(fonts->currentData().toString() == customFamily && edit->font().family() == customFamily,
                  "saved font restored in both selector and controls");
            fonts->setFocus();
            QKeyEvent home(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
            QApplication::sendEvent(fonts, &home);
            check(fonts->currentIndex() == 0 && !cfg.contains(PanelStyle::interfaceFontKey) &&
                      edit->font().family() == defaultFont.family(),
                  "default font immediately restored with keyboard selection");
            check(shutdownMode->currentText() == "直接关闭", "saved shutdown mode restored");
            check(!monitor->isChecked() && !gpu->isEnabled() && gpu->isChecked(), "monitor preferences restored");
            check(rows->currentText() == "双行" && appliedRows == TaskbarRows::Double && !rows->isEnabled(),
                  "row preference restored while monitoring is off");
            check(position->currentText() == "最左侧" && appliedPosition == TaskbarPosition::Left && !position->isEnabled(),
                  "position restored when monitoring is off");
            monitor->click();
            check(rows->isEnabled() && appliedRows == TaskbarRows::Double, "row preference survives reenabling");
            check(gpu->isEnabled() && gpu->isChecked(), "reenabling preserves metric selection");
            check(dark->isChecked() && on->isChecked() && prefs.shortcutText(1) == "Ctrl+Alt+F23",
                  "persisted options");
            check(qinglan->isChecked() && PanelStyle::theme() == PanelStyle::Theme::Qinglan && PanelStyle::darkTheme() &&
                      opacity->isVisible() && opacity->value() == 72,
                  "theme style and opacity restored independently of color mode");
            check(background->value() == 42 && cards->value() == 65 && qFuzzyCompare(PanelStyle::backgroundOpacity(), .58),
                  "qinglan transparency values restored after restart");
            on->click();
            startup.sync();
            check(!startup.contains("DeskTools.ScreenDesk"), "startup disabled");
            jigui->click();
            continue;
        }
        check(!PanelStyle::darkTheme() && !on->isChecked(), "new user defaults");
        check(frost->isChecked() && PanelStyle::tokens().frosted && opacity->isVisible(), "new installs use frosted glass");
        cards->setValue(18);
        classic->click();
        frost->click();
        check(cards->value() == 18 && cfg.value("ui/themeStyle") == "frost" &&
                  PanelStyle::themeFromKey(PanelStyle::themeKey(PanelStyle::Theme::Frost)) == PanelStyle::Theme::Frost,
              "frosted theme round-trip and independent card opacity");
        classic->click();
        check(background->isVisible() && cards->isVisible() && background->value() == 0 && cards->value() == 0,
              "both transparency controls start at their original appearance in classic");
        check(fonts->currentText() == "默认字体" && edit->font().family() == defaultFont.family(), "default interface font");
        const int customIndex = fonts->findData(customFamily);
        check(customIndex > 0, "installed font listed in settings");
        fonts->setCurrentIndex(customIndex);
        check(cfg.value(PanelStyle::interfaceFontKey).toString() == customFamily && edit->font().family() == customFamily &&
                  app.font().pixelSize() == defaultFont.pixelSize() && app.font().families().contains(defaultFont.family()),
              "custom font applies immediately with the original size and fallback family");
        check(classic->isChecked() && PanelStyle::theme() == PanelStyle::Theme::Classic && !opacity->isVisible(),
              "classic remains selectable without rim opacity");
        for (auto *option : {classic, qinglan, jigui, light, dark, follow})
            check(option->isVisible(), "all appearance options visible at once");
        check(monitor->isChecked() && !gpu->isChecked(), "monitor defaults");
        check(rows->currentText() == "自动" && appliedRows == TaskbarRows::Automatic, "default automatic layout");
        check(position->currentText() == "默认" && appliedPosition == TaskbarPosition::Default, "default taskbar position");
        position->setCurrentText("最右侧");
        check(appliedPosition == TaskbarPosition::Right, "switch to right immediately");
        position->setCurrentText("最左侧");
        check(appliedPosition == TaskbarPosition::Left, "switch to left immediately");
        rows->setCurrentText("单行");
        check(appliedRows == TaskbarRows::Single, "single row applied immediately");
        rows->setCurrentText("双行");
        check(appliedRows == TaskbarRows::Double, "double row applied immediately");
        gpu->click();
        dark->click();
        check(PanelStyle::darkTheme(), "theme change");
        const auto classicStyle = PanelStyle::stylesheet();
        clickAt(*qinglan, QPoint(qinglan->width() / 2, 20));
        check(qinglan->isChecked() && !classic->isChecked() && PanelStyle::darkTheme() &&
                  PanelStyle::theme() == PanelStyle::Theme::Qinglan && opacity->isVisible() && opacity->value() == 84,
              "qinglan applies immediately while keeping dark mode");
        opacity->setValue(72);
        background->setValue(42);
        check(cards->value() == 0 && qFuzzyCompare(PanelStyle::backgroundOpacity(), .58),
              "background transparency applies without changing the cards");
        const auto opaqueCards = host.styleSheet();
        cards->setValue(65);
        check(host.styleSheet() != opaqueCards && qFuzzyCompare(PanelStyle::backgroundOpacity(), .58),
              "card transparency restyles cards without changing the background");
        light->click();
        check(!PanelStyle::darkTheme() && PanelStyle::theme() == PanelStyle::Theme::Qinglan, "qinglan light mode");
        jigui->click();
        check(PanelStyle::theme() == PanelStyle::Theme::Jigui && PanelStyle::darkTheme() &&
                  standard->isVisible() && standard->isChecked() && !light->isVisible() && opacity->value() == 88 &&
                  opacity->minimum() == 75,
              "jigui uses its own dark appearance, glow controls and opacity range");
        check(background->value() == 0 && cards->value() == 0, "jigui starts with its own transparency defaults");
        background->setValue(24);
        cards->setValue(37);
        const auto standardAccent = app.palette().color(QPalette::Link);
        soft->click();
        opacity->setValue(80);
        check(PanelStyle::softGlow() && app.palette().color(QPalette::Link) != standardAccent,
              "soft glow changes the active palette immediately");
        qinglan->click();
        check(light->isVisible() && light->isChecked() && !standard->isVisible() && !PanelStyle::darkTheme() &&
                  !PanelStyle::softGlow() && opacity->value() == 72 && background->value() == 42 && cards->value() == 65,
              "leaving jigui restores the previous color mode and independent opacity");
        follow->click();
        check(follow->isChecked() && !light->isChecked() && !dark->isChecked() && cfg.value("ui/theme").toInt() == 2 &&
                  PanelStyle::darkTheme() == (app.styleHints()->colorScheme() == Qt::ColorScheme::Dark),
              "system choice uses the current OS color scheme");
        dark->click();
        qinglan->setFocus();
        QKeyEvent left(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
        QApplication::sendEvent(qinglan, &left);
        check(PanelStyle::darkTheme() && PanelStyle::theme() == PanelStyle::Theme::Classic && !opacity->isVisible() &&
                  classic->hasFocus() && background->value() == 0 && cards->value() == 0 &&
                  PanelStyle::stylesheet() == classicStyle,
              "switching back restores unmodified classic styling");
        qinglan->click();
        check(cfg.value("ui/themeStyle") == "qinglan" && cfg.value("ui/qinglanOpacity").toInt() == 72,
              "theme style and opacity persisted");
        PopupTrace trace;
        rows->view()->window()->installEventFilter(&trace);
        rows->showPopup();
        app.processEvents();
        auto *popup = rows->view()->window();
        const QRect opened = popup->geometry();
        QEventLoop loop;
        QTimer::singleShot(180, &loop, &QEventLoop::quit);
        loop.exec();
        check(popup->geometry() == opened && !trace.initial.isNull() && !trace.shifted, "stable popup bounds");
        rows->hidePopup();
        monitor->click();
        on->click();
        startup.sync();
        check(startup.value("DeskTools.ScreenDesk").toString().endsWith("\" --startup"), "quoted startup command");
        auto assign = [&](QString shortcut) {
            edit->click();
            check(edit->isChecked(), "listening after explicit activation");
            auto chord = QKeySequence(shortcut)[0];
            QKeyEvent key(QEvent::KeyPress, chord.key(), chord.keyboardModifiers());
            QApplication::sendEvent(edit, &key);
            check(!edit->isChecked(), "listening ends after chord");
        };
        assign("Esc");
        assign("A");
        check(prefs.shortcutText(1) == "Ctrl+Alt+F21", "cancel and invalid keys preserve shortcut");
        assign("Ctrl+Alt+F23");
        check(prefs.shortcutText(1) == "Ctrl+Alt+F23", "global hotkey changed");
        edit->click();
        check(prefs.captureRegisteredShortcut(2) && !prefs.captureRegisteredShortcut(2), "hotkey only consumed while listening");
        check(prefs.shortcutText(1) == "Ctrl+Alt+F23" && edit->text() == "Ctrl+Alt+F23",
              "conflict preserves old hotkey");
        auto *pickColor = button(host, "颜色拾取快捷键");
        pickColor->click();
        check(prefs.captureRegisteredShortcut(SettingsPage::PinShortcut) &&
                  prefs.shortcutText(SettingsPage::ColorShortcut) == "Ctrl+Alt+F17" &&
                  pickColor->text() == "Ctrl+Alt+F17",
              "a pin shortcut conflict preserves the existing color picker shortcut");
        check(RegisterHotKey(reinterpret_cast<HWND>(handle), 81, MOD_CONTROL | MOD_ALT, VK_F21), "old key released");
        UnregisterHotKey(reinterpret_cast<HWND>(handle), 81);
        button(host, "清除区域截图快捷键")->click();
        check(prefs.shortcutText(1).isEmpty(), "cleared key");
        assign("Ctrl+Alt+F23");
        pages->setCurrentWidget(health);
        app.processEvents();
        check(shutdownMode->currentText() == "提醒关闭", "existing settings default to countdown");
        auto *date = named<QDateTimeEdit>(*health, "关机时间");
        auto selectTime = [&](int hour, int minute, bool commit) {
            host.activateWindow();
            app.processEvents();
            button(*date, "选择时间")->click();
            app.processEvents();
            QPointer<QWidget> popup = QApplication::activePopupWidget();
            check(popup && popup->objectName() == "timePopup", "time picker opens");
            QWidget *calendar = nullptr;
            for (auto *child : popup->findChildren<QWidget *>())
                if (child->accessibleName() == "日期")
                    calendar = child;
            check(bool(calendar) == date->displayedSections().testFlag(QDateTimeEdit::DaySection), "calendar follows mode");
            if (calendar)
            {
                const auto target = date->date().addDays(1);
                clickButton(*calendar, "选择年份");
                if (date->date().year() != target.year() && date->date().year() % 12 == 0)
                    clickButton(*calendar, "下一页");
                clickButton(*calendar, QString::number(target.year()) + " 年");
                clickButton(*calendar, QString::number(target.month()) + " 月");
                clickButton(*calendar, target.toString(Qt::ISODate));
                check(button(*calendar, target.toString(Qt::ISODate))->isChecked(), "date shows pointer selection");
            }
            auto pickRow = [&](QString title, int row) {
                auto *list = named<QListWidget>(*popup, title);
                auto *vp = list->viewport();
                // Exercise the viewport without moving the user's desktop pointer.
                auto hover = [vp](QPoint pos) {
                    const auto global = vp->mapToGlobal(pos);
                    QEnterEvent enter(pos, vp->mapTo(vp->window(), pos), global);
                    QApplication::sendEvent(vp, &enter);
                    QMouseEvent move(QEvent::MouseMove, pos, global, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(vp, &move);
                };
                auto settle = [&popup] {
                    QEventLoop loop;
                    QTimer::singleShot(210, &loop, &QEventLoop::quit);
                    loop.exec(QEventLoop::ExcludeUserInputEvents);
                    check(popup && popup->isVisible(), "time picker stays open during hover");
                };
                hover(vp->rect().center());
                settle();
                list->scrollToBottom();
                list->scrollToItem(list->item(row), QAbstractItemView::PositionAtCenter);
                app.processEvents(QEventLoop::ExcludeUserInputEvents);
                check(popup && popup->isVisible(), "time picker stays open during scroll");
                const auto nearby = list->visualItemRect(list->item(row + 1)).intersected(vp->rect());
                QEvent leave(QEvent::Leave);
                QApplication::sendEvent(vp, &leave);
                settle();
                const auto idle = vp->grab(nearby).toImage();
                hover(nearby.center());
                settle();
                check(!nearby.isEmpty() && vp->grab(nearby).toImage() != idle, "visible row hover after scroll");
                QPoint at = list->visualItemRect(list->item(row)).center();
                clickAt(*list->viewport(), at);
                check(list->currentRow() == row, "time row selected after scroll");
            };
            pickRow("时", hour);
            pickRow("分", minute);
            button(*popup, commit ? "确定" : "取消")->click();
            app.processEvents();
        };
        const auto originalTime = date->dateTime();
        selectTime(17, 35, false);
        check(originalTime == date->dateTime(), "picker cancel preserves date and time");
        selectTime(17, 35, true);
        check(date->date() == originalTime.date().addDays(1) && date->time() == QTime(17,35), "picker commits date and time");
        auto future = QDateTime::currentDateTime().addSecs(600);
        date->setDateTime(future);
        auto arm = [&] {
            button(host, "启用计划")->click();
            check(cfg.value("power/enabled").toBool(), "schedule armed");
            return cfg.value("power/next").toDateTime();
        };
        auto due = arm();
        shutdownMode->setCurrentText("直接关闭");
        prefs.tick(due);
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeWindow());
        for (auto *w : QApplication::topLevelWidgets())
            if (auto *m = qobject_cast<QMessageBox *>(w); m && m->isVisible())
                box = m;
        check(box && requests == 0, "countdown shown");
        box->button(QMessageBox::Cancel)->click();
        prefs.tick(due.addSecs(61));
        check(requests == 0, "countdown cancelled");
        shutdownMode->setCurrentText("提醒关闭");
        due = arm();
        prefs.tick(due);
        prefs.tick(due.addSecs(60));
        check(requests == 1 && !cfg.value("power/enabled").toBool(), "one-time fires once");
        shutdownMode->setCurrentText("直接关闭");
        due = arm();
        prefs.tick(due.addSecs(-1));
        check(requests == 1, "direct waits until scheduled time");
        prefs.tick(due);
        prefs.tick(due);
        check(requests == 2 && !cfg.value("power/enabled").toBool(), "one-time direct fires immediately and once");
        named<QComboBox>(host, "关机频率")->setCurrentIndex(1);
        selectTime(11, 50, false);
        due = arm();
        busy = true;
        prefs.tick(due);
        check(cfg.value("power/next").toDateTime().date() == due.date().addDays(1) && requests == 2,
              "daily advances when recording");
        busy = false;
        due = cfg.value("power/next").toDateTime();
        prefs.tick(due.addSecs(60));
        check(requests == 2, "missed direct shutdown skipped");
        due = cfg.value("power/next").toDateTime();
        prefs.tick(due);
        prefs.tick(due);
        check(requests == 3 && cfg.value("power/next").toDateTime().date() == due.date().addDays(1),
              "daily direct fires once and advances");
        button(host, "取消计划")->click();
        check(!cfg.value("power/enabled").toBool(), "schedule cancelled");
        cfg.sync();
    }
    puts("Theme, interface font, startup registration, hotkey replacement, popup geometry and shutdown scheduling passed.");
}
