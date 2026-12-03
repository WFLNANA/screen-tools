#include "calendardata.h"
#include "panelstyle.h"

#include <QCloseEvent>
#include <QCommandLineParser>
#include <QImageReader>
#include <QLockFile>
#include <QPainterPath>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QWindow>
#include <windows.h>
#include <objbase.h>
#include <algorithm>

namespace
{
const QString calendarTitle = QStringLiteral("日历 · 简助手");
constexpr int columns = 7;
constexpr int daysPerPage = 42;
const QStringList weekdays{QStringLiteral("一"), QStringLiteral("二"), QStringLiteral("三"), QStringLiteral("四"),
                           QStringLiteral("五"), QStringLiteral("六"), QStringLiteral("日")};

QIcon calendarIcon()
{
    QPixmap icon(48, 48);
    icon.fill(Qt::transparent);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#3675e5"));
    painter.drawRoundedRect(QRectF(2, 3, 44, 43), 10, 10);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPointF(14, 12), 2.2, 2.2);
    painter.drawEllipse(QPointF(34, 12), 2.2, 2.2);
    auto font = painter.font();
    font.setPixelSize(23);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(QRect(0, 14, 48, 29), Qt::AlignCenter, QString::number(QDate::currentDate().day()));
    return QIcon(icon);
}

QLabel *label(const QString &text = {}, const char *style = nullptr)
{
    auto *result = new QLabel(text);
    result->setTextFormat(Qt::PlainText);
    if (style)
        result->setObjectName(QString::fromLatin1(style));
    return result;
}

void paintBackground(QPainter &painter, QRect rect, const QImage &image, int transparency)
{
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath shape;
    shape.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 16, 16);
    painter.save();
    painter.setClipPath(shape);
    painter.setOpacity(1.0 - transparency / 100.0);
    const QColor surface = qApp->palette().color(QPalette::Window);
    if (image.isNull())
        painter.fillRect(rect, surface);
    else
    {
        QImage layer(rect.size(), QImage::Format_RGB32);
        layer.fill(surface);
        QPainter backgroundPainter(&layer);
        backgroundPainter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSizeF imageSize(image.size().scaled(rect.size(), Qt::KeepAspectRatioByExpanding));
        const QRectF target(QPointF(rect.center()) - QPointF(imageSize.width(), imageSize.height()) / 2.0, imageSize);
        backgroundPainter.drawImage(target, image);
        QColor tint = surface;
        tint.setAlphaF(0.48);
        backgroundPainter.fillRect(rect, tint);
        backgroundPainter.end();
        painter.drawImage(rect, layer);
    }
    painter.restore();
    QColor border = qApp->palette().color(QPalette::Mid);
    border.setAlpha(90 * (100 - transparency) / 100);
    painter.setPen(border);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(shape);
}

class DayButton final : public QAbstractButton
{
  public:
    explicit DayButton(bool desktop) : desktop(desktop)
    {
        setMinimumSize(desktop ? QSize(52, 53) : QSize(62, 57));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
    }

    void display(QDate value, const CalendarData::Day &day, bool selected, bool currentMonth, QDate today)
    {
        date = value;
        this->selected = selected;
        inMonth = currentMonth;
        this->today = today == value;
        weekend = value.dayOfWeek() >= 6 && !day.work;
        rest = day.rest;
        caption = !day.festival.isEmpty() ? day.festival : !day.solarTerm.isEmpty() ? day.solarTerm : day.lunarShort;
        badge = this->today ? QStringLiteral("今") : day.work ? QStringLiteral("班") : day.rest ? QStringLiteral("休") : QString{};
        const auto name = QStringLiteral("%1年%2月%3日 %4 %5 %6")
                              .arg(value.year()).arg(value.month()).arg(value.day())
                              .arg(day.lunar, day.festival.isEmpty() ? day.solarTerm : day.festival, badge);
        setAccessibleName(name.simplified() + (selected ? QStringLiteral("，已选中") : QString{}));
        setToolTip(name.simplified());
        update();
    }

    QDate date;

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool dark = PanelStyle::darkTheme();
        const QColor accent = palette().color(QPalette::Link);
        const QRectF area = QRectF(rect()).adjusted(3, 3, -3, -3);
        QColor ink = palette().color(QPalette::Text);
        if (weekend || rest)
            ink = dark ? QColor("#ff8585") : QColor("#a32838");
        if (!inMonth)
            ink = palette().color(QPalette::PlaceholderText);
        if (selected || underMouse() || hasFocus() || today || isDown() || rest)
        {
            QColor fill = rest && !selected ? ink : accent;
            fill.setAlpha(isDown() ? 58 : selected || underMouse() ? 37 : 18);
            p.setBrush(fill);
            p.setPen(selected || hasFocus() || today ? QPen(accent, selected ? 2 : 1) : QPen(Qt::NoPen));
            p.drawRoundedRect(area, 9, 9);
        }

        const auto text = [&](QRect bounds, const QString &value, QFont font, QColor color) {
            p.setFont(font);
            if (desktop)
            {
                const QFontMetrics metrics(font);
                const qreal x = bounds.center().x() - metrics.horizontalAdvance(value) / 2.0;
                const qreal y = bounds.center().y() + (metrics.ascent() - metrics.descent()) / 2.0;
                QPainterPath outline;
                outline.addText(QPointF(x, y), font, value);
                p.strokePath(outline, QPen(dark ? QColor(0, 0, 0, 210) : QColor(255, 255, 255, 222), 2.4,
                                          Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.fillPath(outline, color);
            }
            else
            {
                p.setPen(color);
                p.drawText(bounds, Qt::AlignCenter, value);
            }
        };
        QFont number = font();
        number.setPixelSize(desktop ? 20 : 22);
        number.setBold(true);
        text(QRect(0, 7, width(), 27), QString::number(date.day()), number, ink);
        QFont subtitle = font();
        subtitle.setPixelSize(desktop ? 11 : 12);
        text(QRect(0, 32, width(), 17), caption, subtitle, ink);
        if (!badge.isEmpty())
        {
            const QRectF chip(width() - 20, 2, 17, 16);
            const QColor badgeColor = rest ? QColor("#a32838") : today ? QColor("#285cb3") :
                                      dark ? QColor("#465569") : QColor("#516075");
            p.setPen(Qt::NoPen);
            p.setBrush(badgeColor);
            p.drawRoundedRect(chip, 4, 4);
            p.setPen(Qt::white);
            p.drawText(chip, Qt::AlignCenter, badge);
        }
    }

  private:
    bool desktop;
    bool selected = false;
    bool inMonth = false;
    bool today = false;
    bool weekend = false;
    bool rest = false;
    QString caption, badge;
};

class CalendarView final : public QWidget
{
  public:
    CalendarView(bool desktop, const std::function<void(QDate, bool)> &choose) : choose(choose)
    {
        setObjectName(desktop ? "desktopCalendarView" : "calendarView");
        auto *columnsLayout = new QHBoxLayout(this);
        columnsLayout->setContentsMargins(desktop ? 12 : 15, desktop ? 8 : 13, desktop ? 12 : 15, desktop ? 12 : 15);
        columnsLayout->setSpacing(desktop ? 10 : 14);
        QWidget *calendar = desktop ? new QWidget : PanelStyle::surfaceCard();
        auto *left = new QVBoxLayout(calendar);
        left->setContentsMargins(desktop ? 0 : 13, desktop ? 0 : 13, desktop ? 0 : 13, desktop ? 0 : 13);
        left->setSpacing(7);
        toolbar = new QHBoxLayout;
        toolbar->setSpacing(5);
        month = new QDateEdit;
        month->setObjectName("calendarMonth");
        month->setDisplayFormat(QStringLiteral("yyyy 年 MM 月"));
        month->setDateRange(QDate(1901, 1, 1), QDate(2099, 12, 31));
        month->setButtonSymbols(QAbstractSpinBox::NoButtons);
        month->setKeyboardTracking(false);
        month->setMinimumWidth(112);
        month->setAccessibleName(QStringLiteral("选择年月"));
        auto *previous = button(QStringLiteral("‹"), QStringLiteral("上个月"));
        auto *next = button(QStringLiteral("›"), QStringLiteral("下个月"));
        auto *today = button(QStringLiteral("今天"));
        auto *holiday = button(QStringLiteral("节假日"));
        auto *menu = new QMenu(holiday);
        holiday->setMenu(menu);
        PanelStyle::styleMenu(*menu);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] {
            menu->clear();
            for (const auto &slot : CalendarData::holidays())
                if (slot.first.year() == selected.year())
                {
                    const QString title = QString::fromUtf8(slot.name) + QStringLiteral("  ") + slot.first.toString("M/d");
                    connect(menu->addAction(title), &QAction::triggered, this, [this, date = slot.first] { this->choose(date, false); });
                }
            if (menu->isEmpty())
                menu->addAction(QStringLiteral("暂无本年放假安排"))->setEnabled(false);
        });
        connect(month, &QDateEdit::dateChanged, this, [this](QDate date) { this->choose(date, false); });
        connect(previous, &QPushButton::clicked, this, [this] { this->choose(selected.addMonths(-1), false); });
        connect(next, &QPushButton::clicked, this, [this] { this->choose(selected.addMonths(1), false); });
        connect(today, &QPushButton::clicked, this, [this] { this->choose(QDate::currentDate(), false); });
        toolbar->addWidget(month);
        toolbar->addWidget(previous);
        toolbar->addWidget(next);
        toolbar->addWidget(today);
        toolbar->addWidget(holiday);
        toolbar->addStretch();
        left->addLayout(toolbar);
        auto *grid = new QGridLayout;
        grid->setSpacing(2);
        left->addLayout(grid, 1);
        for (int column = 0; column < columns; ++column)
        {
            auto *heading = label(weekdays[column], desktop ? "calendarDesktopLabel" : "calendarWeekday");
            heading->setAlignment(Qt::AlignCenter);
            grid->addWidget(heading, 0, column);
            grid->setColumnStretch(column, 1);
        }
        for (int index = 0; index < daysPerPage; ++index)
        {
            auto *cell = new DayButton(desktop);
            cell->setObjectName(QStringLiteral("calendarDay%1").arg(index));
            connect(cell, &QAbstractButton::clicked, this, [this, cell] { this->choose(cell->date, true); });
            cell->installEventFilter(this);
            grid->addWidget(cell, index / columns + 1, index % columns);
            cells.push_back(cell);
        }
        columnsLayout->addWidget(calendar, 1);

        detail = desktop ? new QWidget : PanelStyle::surfaceCard();
        detail->setMinimumWidth(desktop ? 194 : 222);
        auto *side = new QVBoxLayout(detail);
        side->setContentsMargins(13, 12, 13, 12);
        side->setSpacing(7);
        dateHeading = label({}, "calendarDateHeading");
        dateHeading->setAlignment(Qt::AlignCenter);
        side->addWidget(dateHeading);
        dayTile = label({}, "calendarDateTile");
        dayTile->setAlignment(Qt::AlignCenter);
        dayTile->setFixedSize(68, 68);
        side->addWidget(dayTile, 0, Qt::AlignHCenter);
        lunar = label({}, "calendarDateHeading");
        lunar->setAlignment(Qt::AlignCenter);
        side->addWidget(lunar);
        yearLine = label({}, "calendarDetailText");
        yearLine->setAlignment(Qt::AlignCenter);
        side->addWidget(yearLine);
        weekday = addDetail(side, QStringLiteral("周次"));
        zodiac = addDetail(side, QStringLiteral("生肖"));
        sign = addDetail(side, QStringLiteral("星座"));
        solar = addDetail(side, QStringLiteral("节气 / 节日"));
        phase = addDetail(side, QStringLiteral("月相 · 约"));
        holidayInfo = addDetail(side, QStringLiteral("放假安排"));
        side->addStretch();
        columnsLayout->addWidget(detail);
        if (desktop)
        {
            // A narrow contrast backing keeps headings and date information readable over photographs.
            const auto headings = findChildren<QLabel *>();
            for (auto *heading : headings)
                if (heading != dayTile)
                    heading->setProperty("calendarDesktopInk", true);
        }
    }

    void showDetails(bool visible)
    {
        detail->setVisible(visible);
        updateGeometry();
    }

    void display(QDate date, QDate today)
    {
        selected = date;
        const QSignalBlocker blocker(month);
        month->setDate(date);
        const QDate first(date.year(), date.month(), 1);
        const QDate start = first.addDays(1 - first.dayOfWeek());
        for (int index = 0; index < cells.size(); ++index)
        {
            const auto value = start.addDays(index);
            cells[index]->display(value, CalendarData::day(value), value == date, value.month() == date.month(), today);
        }
        const CalendarData::Day info = CalendarData::day(date);
        dateHeading->setText(date.toString("yyyy-MM-dd") + QStringLiteral("  周") + weekdays[date.dayOfWeek() - 1]);
        dayTile->setText(QString::number(date.day()));
        lunar->setText(info.lunar);
        yearLine->setText(info.yearName);
        setDetail(weekday, QStringLiteral("第 %1 周 · 第 %2 天").arg(date.weekNumber()).arg(date.dayOfYear()));
        setDetail(zodiac, info.zodiac);
        setDetail(sign, info.sign);
        QStringList events{info.solarTerm, info.festival};
        events.removeAll(QString{});
        setDetail(solar, events.join(QStringLiteral(" · ")));
        setDetail(phase, info.moon);
        setDetail(holidayInfo, info.work ? QStringLiteral("补班") : info.rest ? info.holiday + QStringLiteral(" · 休息") : QString{});
    }

    void focusDate(QDate date)
    {
        for (auto *cell : cells)
            if (cell->date == date)
            {
                cell->setFocus(Qt::OtherFocusReason);
                return;
            }
    }

    QHBoxLayout *toolbar = nullptr;

  protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::KeyPress)
            return QWidget::eventFilter(object, event);
        auto *cell = static_cast<DayButton *>(object);
        QDate target = cell->date;
        switch (static_cast<QKeyEvent *>(event)->key())
        {
        case Qt::Key_Left: target = target.addDays(-1); break;
        case Qt::Key_Right: target = target.addDays(1); break;
        case Qt::Key_Up: target = target.addDays(-7); break;
        case Qt::Key_Down: target = target.addDays(7); break;
        case Qt::Key_PageUp: target = target.addMonths(-1); break;
        case Qt::Key_PageDown: target = target.addMonths(1); break;
        case Qt::Key_Home: target = QDate::currentDate(); break;
        default: return QWidget::eventFilter(object, event);
        }
        choose(target, true);
        return true;
    }

  private:
    struct DetailRow { QWidget *row; QLabel *value; };

    static QPushButton *button(const QString &text, const QString &name = {})
    {
        auto *result = new QPushButton(text);
        if (!name.isEmpty())
        {
            result->setAccessibleName(name);
            result->setToolTip(name);
        }
        return result;
    }

    static DetailRow addDetail(QVBoxLayout *side, const QString &name)
    {
        auto *row = new QWidget;
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 3, 0, 3);
        auto *title = label(name, "calendarDetailKey");
        auto *value = label({}, "calendarDetailText");
        value->setWordWrap(true);
        layout->addWidget(title, 0, Qt::AlignTop);
        layout->addWidget(value, 1, Qt::AlignLeft);
        side->addWidget(row);
        return {row, value};
    }

    static void setDetail(DetailRow item, const QString &value)
    {
        item.value->setText(value);
        item.row->setVisible(!value.isEmpty());
    }

    std::function<void(QDate, bool)> choose;
    QDate selected;
    QVector<DayButton *> cells;
    QDateEdit *month = nullptr;
    QWidget *detail = nullptr;
    QLabel *dateHeading = nullptr, *dayTile = nullptr, *lunar = nullptr, *yearLine = nullptr;
    DetailRow weekday{}, zodiac{}, sign{}, solar{}, phase{}, holidayInfo{};
};

class CalendarWindow final : public QWidget
{
  public:
    std::function<bool()> keepRunning;

  protected:
    bool nativeEvent(const QByteArray &kind, void *message, qintptr *result) override
    {
        return PanelStyle::panelResizeEvent(*this, message, result) || QWidget::nativeEvent(kind, message, result);
    }

    void closeEvent(QCloseEvent *event) override
    {
        if (keepRunning())
        {
            event->ignore();
            showMinimized();
        }
        else
            event->accept();
    }
};

class DesktopWindow final : public QWidget
{
  public:
    DesktopWindow()
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
    {
        setObjectName("desktopCalendar");
        setWindowTitle(QStringLiteral("桌面日历"));
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_QuitOnClose, false);
        owner.setFlags(Qt::Tool);
        owner.create();
        zOrderTimer.setInterval(350);
        connect(&zOrderTimer, &QTimer::timeout, this, [this] { placeAboveDesktop(); });
    }

    ~DesktopWindow() override
    {
        if (windowHandle())
            windowHandle()->setTransientParent(nullptr);
    }

    void present(bool locked, const QPoint &position)
    {
        if (windowFlags().testFlag(Qt::WindowTransparentForInput) != locked)
            setWindowFlag(Qt::WindowTransparentForInput, locked);
        winId();
        windowHandle()->setTransientParent(&owner);
        move(position);
        show();
        placeAboveDesktop();
        if (!zOrderTimer.isActive())
            zOrderTimer.start();
    }

    void appearance(const QImage &image, int transparency)
    {
        this->image = image;
        this->transparency = transparency;
        update();
    }

    std::function<void()> moved;

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        paintBackground(painter, rect(), image, transparency);
    }

    void moveEvent(QMoveEvent *) override
    {
        if (moved)
            moved();
    }

    void hideEvent(QHideEvent *event) override
    {
        zOrderTimer.stop();
        QWidget::hideEvent(event);
    }

  private:
    void placeAboveDesktop()
    {
        if (!isVisible())
            return;
        const auto window = reinterpret_cast<HWND>(winId());
        HWND icons = nullptr;
        EnumWindows([](HWND candidate, LPARAM context) -> BOOL {
            if (!IsWindowVisible(candidate) || !FindWindowExW(candidate, nullptr, L"SHELLDLL_DefView", nullptr))
                return TRUE;
            *reinterpret_cast<HWND *>(context) = candidate;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&icons));
        if (!icons)
            icons = GetShellWindow();
        if (!icons)
            return;

        // Explorer can move the icon window forward on Show Desktop. Keep the widget
        // above it without activating it or leaving it in the topmost band.
        static constexpr UINT flags = SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER;
        const auto foreground = GetForegroundWindow();
        if (foreground == icons || foreground == GetShellWindow())
        {
            for (HWND current = GetWindow(icons, GW_HWNDPREV); current; current = GetWindow(current, GW_HWNDPREV))
                if (current == window)
                    return;
            // On Show Desktop, Explorer can reject a direct reorder in the normal band.
            // Reenter that band above Explorer, then leave application focus unchanged.
            SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, flags);
            SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
            return;
        }
        HWND previous = GetWindow(icons, GW_HWNDPREV);
        while (previous && !IsWindowVisible(previous))
            previous = GetWindow(previous, GW_HWNDPREV);
        if (previous == window)
            return;
        const auto insertAfter = previous && !(GetWindowLongPtrW(previous, GWL_EXSTYLE) & WS_EX_TOPMOST) ?
                                 previous : HWND_TOP;
        SetWindowPos(window, insertAfter, 0, 0, 0, 0, flags);
    }

    QWindow owner;
    QTimer zOrderTimer;
    QImage image;
    int transparency = 0;
};

class DesktopGrip final : public QPushButton
{
  public:
    DesktopGrip() : QPushButton(QStringLiteral("拖动日历"))
    {
        setObjectName("calendarGrip");
        setAccessibleName(QStringLiteral("拖动桌面日历"));
        setCursor(Qt::SizeAllCursor);
        setFocusPolicy(Qt::NoFocus);
    }

  protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && window()->windowHandle())
            window()->windowHandle()->startSystemMove();
        event->accept();
    }
};

class AppearancePreview final : public QWidget
{
  public:
    AppearancePreview(const QImage &image, const int &transparency) : image(image), transparency(transparency)
    {
        setFixedHeight(112);
        setAccessibleName(QStringLiteral("桌面背景预览"));
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QColor checker = palette().color(QPalette::AlternateBase);
        p.fillRect(rect(), palette().color(QPalette::Base));
        for (int x = 0; x < width(); x += 12)
            for (int y = 0; y < height(); y += 12)
                if ((x / 12 + y / 12) % 2)
                    p.fillRect(x, y, 12, 12, checker);
        paintBackground(p, rect(), image, transparency);
        p.setPen(palette().color(QPalette::Text));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("桌面日历"));
    }

  private:
    const QImage &image;
    const int &transparency;
};

class Calendar
{
  public:
    explicit Calendar(const QDir &data)
        : settings(data.filePath("calendar.ini"), QSettings::IniFormat), backgroundPath(data.filePath("desktop-background.png")),
          tray(calendarIcon())
    {
        selected = today = QDate::currentDate();
        showDetails = settings.value("showDetails", true).toBool();
        locked = settings.value("desktop/locked", false).toBool();
        transparency = qBound(0, settings.value("desktop/transparency", 0).toInt(), 100);
        background.load(backgroundPath);
        main.setObjectName("panel");
        main.setWindowTitle(calendarTitle);
        main.setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);
        main.setWindowIcon(calendarIcon());
        main.setAttribute(Qt::WA_QuitOnClose, false);
        PanelStyle::roundWindow(main, 19);
        main.keepRunning = [this] {
            if (desktopEnabled)
                return true;
            quit();
            return false;
        };
        auto *layout = new QVBoxLayout(&main);
        constexpr int shadow = PanelStyle::panelShadowMargin;
        layout->setContentsMargins(shadow, shadow, shadow, shadow);
        layout->setSpacing(0);
        auto *titleBar = new PanelStyle::TitleBar;
        auto *heading = label(QStringLiteral("日历"), "calendarTitle");
        heading->setAttribute(Qt::WA_TransparentForMouseEvents);
        static_cast<QHBoxLayout *>(titleBar->layout())->insertWidget(0, heading);
        layout->addWidget(titleBar);
        view = new CalendarView(false, [this](QDate date, bool focus) { select(date, focus ? view : nullptr); });
        layout->addWidget(view);
        details = PanelStyle::toggle(QStringLiteral("显示详细信息"));
        details->setObjectName("calendarShowDetails");
        details->setAccessibleName(QStringLiteral("显示详细信息"));
        details->setChecked(showDetails);
        connect(details, &QCheckBox::toggled, &main, [this](bool enabled) { setDetails(enabled); });
        view->toolbar->addWidget(label(QStringLiteral("详情")));
        view->toolbar->addWidget(details);
        auto *appearance = new QPushButton(QStringLiteral("桌面外观"));
        appearance->setObjectName("calendarAppearance");
        connect(appearance, &QPushButton::clicked, &main, [this] { editAppearance(); });
        view->toolbar->addWidget(appearance);
        send = new QPushButton;
        send->setObjectName("accent");
        connect(send, &QPushButton::clicked, &main, [this] { setDesktop(!desktopEnabled); });
        view->toolbar->addWidget(send);

        auto *desktopLayout = new QVBoxLayout(&desktop);
        desktopLayout->setContentsMargins(12, 9, 12, 0);
        desktopLayout->setSpacing(3);
        auto *tools = new QHBoxLayout;
        grip = new DesktopGrip;
        tools->addWidget(grip);
        lockMark = label(QStringLiteral("已锁定"), "calendarLockMark");
        tools->addWidget(lockMark);
        tools->addStretch();
        lock = new QPushButton(QStringLiteral("锁定"));
        lock->setObjectName("calendarDesktopLock");
        lock->setIcon(PanelStyle::icon(PanelStyle::Glyph::Lock));
        connect(lock, &QPushButton::clicked, &main, [this] { setLocked(true); });
        tools->addWidget(lock);
        desktopLayout->addLayout(tools);
        auto *desktopContents = new CalendarView(true, [this](QDate date, bool) { select(date); });
        desktopView = desktopContents;
        desktopLayout->addWidget(desktopContents);
        desktop.appearance(background, transparency);

        tray.setToolTip(QStringLiteral("简助手日历"));
        trayMenu = new QMenu;
        PanelStyle::styleMenu(*trayMenu);
        connect(trayMenu->addAction(QStringLiteral("打开日历")), &QAction::triggered, &main, [this] { openMain(); });
        lockAction = trayMenu->addAction(QString{});
        connect(lockAction, &QAction::triggered, &main, [this] { setLocked(!locked); });
        auto *reposition = trayMenu->addMenu(QStringLiteral("移动到屏幕角落"));
        PanelStyle::styleMenu(*reposition);
        const QStringList corners{QStringLiteral("左上"), QStringLiteral("右上"), QStringLiteral("左下"), QStringLiteral("右下")};
        for (int index = 0; index < corners.size(); ++index)
            connect(reposition->addAction(corners[index]), &QAction::triggered, &main,
                    [this, index] { moveToCorner(index); });
        positionMenu = reposition;
        resetAction = trayMenu->addAction(QStringLiteral("重置位置"));
        connect(resetAction, &QAction::triggered, &main, [this] { moveToCorner(1); });
        connect(trayMenu->addAction(QStringLiteral("桌面外观")), &QAction::triggered, &main, [this] {
            openMain();
            editAppearance();
        });
        auto *detailAction = trayMenu->addAction(QStringLiteral("显示详细信息"));
        detailAction->setCheckable(true);
        detailAction->setChecked(showDetails);
        connect(detailAction, &QAction::toggled, details, &QCheckBox::setChecked);
        connect(details, &QCheckBox::toggled, detailAction, &QAction::setChecked);
        removeAction = trayMenu->addAction(QStringLiteral("移出桌面"));
        connect(removeAction, &QAction::triggered, &main, [this] { setDesktop(false); });
        trayMenu->addSeparator();
        connect(trayMenu->addAction(QStringLiteral("退出日历")), &QAction::triggered, &main, [this] { quit(); });
        tray.setContextMenu(trayMenu);
        connect(&tray, &QSystemTrayIcon::activated, &main, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                openMain();
        });

        positionWrite.setSingleShot(true);
        positionWrite.setInterval(200);
        connect(&positionWrite, &QTimer::timeout, &main, [this] { savePosition(); });
        desktop.moved = [this] { if (desktopEnabled && !placing) positionWrite.start(); };
        for (auto *screen : QGuiApplication::screens())
            watchScreen(screen);
        connect(qApp, &QGuiApplication::screenAdded, &main, [this](QScreen *screen) { watchScreen(screen); });
        connect(qApp, &QGuiApplication::screenRemoved, &main, [this] {
            QTimer::singleShot(0, &main, [this] { fitDesktop(); });
        });
        clock.setInterval(15000);
        connect(&clock, &QTimer::timeout, &main, [this] {
            const QDate now = QDate::currentDate();
            if (now == today)
                return;
            if (selected == today)
                selected = now;
            today = now;
            refresh();
        });
        clock.start();
        PanelStyle::enablePanelResize(main);
        refresh();
        openMain();
    }

    ~Calendar()
    {
        tray.setContextMenu(nullptr);
        delete trayMenu;
    }

  private:
    template <typename Sender, typename Signal, typename Receiver, typename Callback>
    static void connect(Sender *sender, Signal signal, Receiver *receiver, Callback callback)
    {
        QObject::connect(sender, signal, receiver, callback);
    }

    void openMain()
    {
        main.showNormal();
        main.raise();
        main.activateWindow();
    }

    void select(QDate value, CalendarView *focus = nullptr)
    {
        if (value < QDate(1901, 1, 1) || value > QDate(2099, 12, 31))
            return;
        selected = value;
        refresh();
        if (focus)
            focus->focusDate(value);
    }

    void setDetails(bool enabled)
    {
        showDetails = enabled;
        settings.setValue("showDetails", enabled);
        refresh();
        main.adjustSize();
        fitDesktop();
    }

    void refresh()
    {
        view->showDetails(showDetails);
        desktopView->showDetails(showDetails);
        view->display(selected, today);
        desktopView->display(selected, today);
        send->setText(desktopEnabled ? QStringLiteral("移出桌面") : QStringLiteral("发送到桌面"));
        lockAction->setText(locked ? QStringLiteral("解锁桌面日历") : QStringLiteral("锁定桌面日历"));
        lockAction->setEnabled(desktopEnabled);
        resetAction->setEnabled(desktopEnabled && !locked);
        positionMenu->setEnabled(desktopEnabled && !locked);
        removeAction->setEnabled(desktopEnabled);
        grip->setVisible(!locked);
        lock->setVisible(!locked);
        lockMark->setVisible(locked);
    }

    void setDesktop(bool enabled)
    {
        if (enabled && !QSystemTrayIcon::isSystemTrayAvailable())
        {
            PanelStyle::information(&main, QStringLiteral("桌面日历"), QStringLiteral("系统托盘暂不可用，请恢复 Windows 任务栏后重试。"));
            return;
        }
        if (enabled == desktopEnabled)
            return;
        if (!enabled)
            savePosition();
        desktopEnabled = enabled;
        refresh();
        if (!enabled)
        {
            desktop.hide();
            tray.hide();
            openMain();
            return;
        }
        tray.show();
        desktop.adjustSize();
        const auto saved = settings.value("desktop/position");
        const QPoint position = saved.isValid() ? saved.toPoint() : cornerPosition(1);
        place(position);
        main.showMinimized();
    }

    void setLocked(bool enabled)
    {
        if (!desktopEnabled || locked == enabled)
            return;
        const QPoint position = desktop.pos();
        locked = enabled;
        settings.setValue("desktop/locked", locked);
        refresh();
        place(position);
    }

    void savePosition()
    {
        if (desktopEnabled)
        {
            settings.setValue("desktop/position", desktop.pos());
            settings.sync();
        }
    }

    void watchScreen(QScreen *screen)
    {
        connect(screen, &QScreen::availableGeometryChanged, &main, [this] { fitDesktop(); });
    }

    void fitDesktop()
    {
        if (desktopEnabled)
            place(desktop.pos());
    }

    QPoint cornerPosition(int corner) const
    {
        QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
        if (!screen)
            screen = main.screen();
        const QRect area = screen->availableGeometry().adjusted(16, 16, -16, -16);
        return QPoint(corner % 2 ? area.right() - desktop.width() + 1 : area.left(),
                      corner >= 2 ? area.bottom() - desktop.height() + 1 : area.top());
    }

    void moveToCorner(int corner)
    {
        if (desktopEnabled && !locked)
            place(cornerPosition(corner));
    }

    void place(QPoint position)
    {
        placing = true;
        desktop.adjustSize();
        QScreen *screen = QGuiApplication::screenAt(position + QPoint(8, 8));
        if (!screen)
        {
            screen = QGuiApplication::primaryScreen();
            position = screen->availableGeometry().topLeft() + QPoint(16, 16);
        }
        const QRect area = screen->availableGeometry();
        const int x = qBound(area.left(), position.x(), qMax(area.left(), area.right() - desktop.width() + 1));
        const int y = qBound(area.top(), position.y(), qMax(area.top(), area.bottom() - desktop.height() + 1));
        desktop.present(locked, {x, y});
        placing = false;
        savePosition();
    }

    void editAppearance()
    {
        QDialog dialog(&main, Qt::Dialog);
        dialog.setWindowTitle(QStringLiteral("桌面外观"));
        PanelStyle::styleDialog(dialog);
        auto *layout = new QVBoxLayout(&dialog);
        auto *preview = new AppearancePreview(background, transparency);
        layout->addWidget(preview);
        auto *tools = new QHBoxLayout;
        auto *choose = new QPushButton(QStringLiteral("选择背景图"));
        auto *reset = new QPushButton(QStringLiteral("恢复主题背景"));
        choose->setObjectName("calendarChooseImage");
        reset->setEnabled(!background.isNull());
        tools->addWidget(choose);
        tools->addWidget(reset);
        layout->addLayout(tools);
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setObjectName("calendarTransparency");
        slider->setAccessibleName(QStringLiteral("背景透明度"));
        slider->setRange(0, 100);
        slider->setValue(transparency);
        auto *value = label(QStringLiteral("背景透明度   %1%").arg(transparency));
        layout->addWidget(value);
        layout->addWidget(slider);
        auto *done = new QPushButton(QStringLiteral("完成"));
        done->setObjectName("accent");
        connect(done, &QPushButton::clicked, &dialog, &QDialog::accept);
        layout->addWidget(done, 0, Qt::AlignRight);
        connect(slider, &QSlider::valueChanged, &dialog, [this, value, preview](int amount) {
            transparency = amount;
            settings.setValue("desktop/transparency", amount);
            value->setText(QStringLiteral("背景透明度   %1%").arg(amount));
            desktop.appearance(background, transparency);
            preview->update();
        });
        connect(choose, &QPushButton::clicked, &dialog, [this, preview, reset, &dialog] {
            const QString path = QFileDialog::getOpenFileName(&dialog, QStringLiteral("选择背景图"),
                                                             QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                             QStringLiteral("图片 (*.png *.jpg *.jpeg *.bmp)"));
            if (path.isEmpty())
                return;
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const QSize size = reader.size();
            if (size.width() > 2400 || size.height() > 2400)
                reader.setScaledSize(size.scaled(QSize(2400, 2400), Qt::KeepAspectRatio));
            const QImage image = reader.read();
            if (image.isNull())
            {
                PanelStyle::information(&dialog, QStringLiteral("无法读取背景图"), reader.errorString());
                return;
            }
            QSaveFile output(backgroundPath);
            if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG") || !output.commit())
            {
                PanelStyle::information(&dialog, QStringLiteral("桌面外观"), QStringLiteral("无法保存背景图。"));
                return;
            }
            background = image;
            desktop.appearance(background, transparency);
            reset->setEnabled(true);
            preview->update();
        });
        connect(reset, &QPushButton::clicked, &dialog, [this, preview, reset, &dialog] {
            if (QFile::exists(backgroundPath) && !QFile::remove(backgroundPath))
            {
                PanelStyle::information(&dialog, QStringLiteral("桌面外观"), QStringLiteral("无法移除已保存的背景图。"));
                return;
            }
            background = {};
            desktop.appearance(background, transparency);
            reset->setEnabled(false);
            preview->update();
        });
        dialog.setMinimumWidth(340);
        dialog.exec();
        settings.sync();
    }

    void quit()
    {
        savePosition();
        settings.sync();
        desktopEnabled = false;
        tray.hide();
        desktop.hide();
        qApp->quit();
    }

    CalendarWindow main;
    DesktopWindow desktop;
    QSettings settings;
    QString backgroundPath;
    QImage background;
    QDate selected, today;
    QTimer clock, positionWrite;
    QSystemTrayIcon tray;
    QMenu *trayMenu = nullptr, *positionMenu = nullptr;
    QAction *lockAction = nullptr, *resetAction = nullptr, *removeAction = nullptr;
    CalendarView *view = nullptr, *desktopView = nullptr;
    QPushButton *send = nullptr, *lock = nullptr;
    DesktopGrip *grip = nullptr;
    QLabel *lockMark = nullptr;
    QCheckBox *details = nullptr;
    int transparency = 0;
    bool locked = false, desktopEnabled = false, showDetails = true, placing = false;
};

void applyTheme(bool dark)
{
    PanelStyle::setTheme(dark);
    const auto palette = qApp->palette();
    const QColor text = palette.color(QPalette::Text);
    const QColor muted = palette.color(QPalette::PlaceholderText);
    qApp->setStyleSheet(PanelStyle::stylesheet() + QStringLiteral(R"(
QLabel#calendarTitle { font-size: 16px; font-weight: 650; padding-left: 12px; }
QLabel#calendarWeekday, QLabel#calendarDateHeading { font-weight: 600; }
QLabel#calendarDetailKey { color: %1; font-size: 12px; }
QLabel#calendarDetailText { font-size: 12px; }
QLabel#calendarDateTile { color: white; background: #3269d2; border-radius: 12px; font-size: 38px; font-weight: 650; }
QLabel[calendarDesktopInk="true"] { background: %2; color: %3; border-radius: 5px; padding: 2px 4px; }
QLabel#calendarLockMark { background: %2; color: %3; border-radius: 5px; padding: 4px 8px; }
QPushButton#calendarGrip { padding: 2px 10px; }
)").arg(muted.name(), dark ? "#30343b" : "#f4f9fd", text.name()));
}
}

int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto uninitialize = qScopeGuard([com] { if (SUCCEEDED(com)) CoUninitialize(); });
    QApplication app(argc, argv);
    app.setApplicationName("DeskCalendar");
    app.setApplicationDisplayName(calendarTitle);
    app.setWindowIcon(calendarIcon());
    app.setQuitOnLastWindowClosed(false);
    app.setStyle("Fusion");
    app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));
    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption dataOption("data-dir", QStringLiteral("插件数据目录"), "path");
    const QCommandLineOption themeOption("theme", QStringLiteral("简助手主题"), "light|dark");
    parser.addOptions({dataOption, themeOption});
    parser.process(app);
    const QString theme = parser.value(themeOption);
    applyTheme(theme.isEmpty() ? app.styleHints()->colorScheme() == Qt::ColorScheme::Dark : theme == "dark");
    if (theme.isEmpty())
        QObject::connect(app.styleHints(), &QStyleHints::colorSchemeChanged, &app,
                         [](Qt::ColorScheme scheme) { applyTheme(scheme == Qt::ColorScheme::Dark); });
    const QDir data(parser.isSet(dataOption) ? parser.value(dataOption) :
                    QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("DeskTools/Plugins/calendar/data"));
    if (!QDir().mkpath(data.absolutePath()))
    {
        PanelStyle::information(nullptr, QStringLiteral("日历"), QStringLiteral("无法创建插件数据目录。"));
        return 1;
    }
    QLockFile instance(data.filePath("calendar.lock"));
    instance.setStaleLockTime(0);
    if (!instance.tryLock())
    {
        if (instance.error() == QLockFile::LockFailedError)
        {
            if (const auto window = FindWindowW(nullptr, L"日历 · 简助手"))
            {
                ShowWindow(window, SW_RESTORE);
                SetForegroundWindow(window);
            }
            return 0;
        }
        PanelStyle::information(nullptr, QStringLiteral("日历"), QStringLiteral("无法写入插件数据目录。"));
        return 1;
    }
    Calendar calendar(data);
    return app.exec();
}
