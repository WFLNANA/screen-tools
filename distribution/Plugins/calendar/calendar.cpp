#include "calendardata.h"
#include "ui/panelstyle.h"

#include <QCloseEvent>
#include <QCommandLineParser>
#include <QImageReader>
#include <QLockFile>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QWindow>
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <optional>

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

QPushButton *actionButton(const QString &title, const char *name = nullptr)
{
    auto *button = new QPushButton(title);
    if (name)
        button->setObjectName(QString::fromLatin1(name));
    button->setCursor(Qt::PointingHandCursor);
    button->setMinimumHeight(36);
    return button;
}

QToolButton *iconButton(PanelStyle::Glyph glyph, const QString &name)
{
    auto *button = new QToolButton;
    button->setObjectName("pluginIcon");
    button->setProperty("calendarGlyph", static_cast<int>(glyph));
    button->setIcon(PanelStyle::icon(glyph, false, qApp->palette().color(QPalette::Text)));
    button->setIconSize({20, 20});
    button->setFixedSize(36, 36);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setCursor(Qt::PointingHandCursor);
    button->setAccessibleName(name);
    button->setToolTip(name);
    return button;
}

void separateTools(QHBoxLayout &toolbar)
{
    auto *divider = new QFrame;
    divider->setObjectName("deskToolBarDivider");
    divider->setFixedSize(1, 18);
    toolbar.addWidget(divider, 0, Qt::AlignVCenter);
}

PanelStyle::TitleBar *titleBar(const QString &name)
{
    auto *bar = new PanelStyle::TitleBar;
    auto *heading = label(name, "calendarTitle");
    heading->setAttribute(Qt::WA_TransparentForMouseEvents);
    static_cast<QHBoxLayout *>(bar->layout())->insertWidget(0, heading);
    return bar;
}

struct DesktopAppearance
{
    QImage image;
    QColor backgroundColor;
    QColor textColor;
    int transparency = 0;

    QColor background() const
    {
        return backgroundColor.isValid() ? backgroundColor
                                         : QColor(PanelStyle::darkTheme() ? "#182641" : "#edf4ff");
    }

    QColor text() const
    {
        return textColor.isValid() ? textColor : QColor(PanelStyle::darkTheme() ? "#f2f7ff" : "#172a49");
    }
};

void paintBackground(QPainter &painter, QRect rect, const DesktopAppearance &appearance)
{
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath shape;
    shape.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 16, 16);
    painter.save();
    painter.setClipPath(shape);
    painter.setOpacity(1.0 - appearance.transparency / 100.0);
    const QColor surface = appearance.background();
    if (appearance.image.isNull())
        painter.fillRect(rect, surface);
    else
    {
        QImage layer(rect.size(), QImage::Format_RGB32);
        layer.fill(surface);
        QPainter backgroundPainter(&layer);
        backgroundPainter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSizeF imageSize(appearance.image.size().scaled(rect.size(), Qt::KeepAspectRatioByExpanding));
        const QRectF target(QPointF(rect.center()) - QPointF(imageSize.width(), imageSize.height()) / 2.0, imageSize);
        backgroundPainter.drawImage(target, appearance.image);
        QColor tint = surface;
        tint.setAlphaF(0.48);
        backgroundPainter.fillRect(rect, tint);
        backgroundPainter.end();
        painter.drawImage(rect, layer);
    }
    painter.restore();
    QColor border = qApp->palette().color(QPalette::Mid);
    border.setAlpha(90 * (100 - appearance.transparency) / 100);
    painter.setPen(border);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(shape);
}

class DayButton final : public QAbstractButton
{
  public:
    explicit DayButton(bool desktop)
    {
        setMinimumSize(desktop ? QSize(52, 53) : QSize(62, 57));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
    }

    void setTextColor(const QColor &color)
    {
        customText = color;
        update();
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
        if (customText.isValid())
        {
            ink = customText;
            if (!inMonth)
                ink.setAlpha(160);
        }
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
            p.setPen(color);
            p.drawText(bounds, Qt::AlignCenter, value);
        };
        QFont number = font();
        number.setPixelSize(21);
        number.setBold(true);
        text(QRect(0, 7, width(), 27), QString::number(date.day()), number, ink);
        QFont subtitle = font();
        subtitle.setPixelSize(12);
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
    bool selected = false;
    bool inMonth = false;
    bool today = false;
    bool weekend = false;
    bool rest = false;
    QString caption, badge;
    QColor customText;
};

class CalendarView final : public QWidget
{
  public:
    CalendarView(bool desktop, const std::function<void(QDate, bool)> &choose) : choose(choose)
    {
        setObjectName(desktop ? "desktopCalendarView" : "calendarView");
        auto *shell = new QVBoxLayout(this);
        shell->setContentsMargins(desktop ? 10 : 15, desktop ? 8 : 6, desktop ? 10 : 15, desktop ? 10 : 15);
        shell->setSpacing(10);
        auto *bar = PanelStyle::toolBar();
        bar->setAccessibleName(QStringLiteral("日历工具栏"));
        bar->setProperty("deskTransparentControl", desktop);
        toolbar = new QHBoxLayout(bar);
        toolbar->setContentsMargins(6, 5, 6, 5);
        toolbar->setSpacing(6);
        shell->addWidget(bar);
        auto *columnsLayout = new QHBoxLayout;
        columnsLayout->setSpacing(desktop ? 10 : 14);
        shell->addLayout(columnsLayout, 1);
        QWidget *calendar = desktop ? new QWidget : PanelStyle::surfaceCard();
        auto *left = new QVBoxLayout(calendar);
        left->setContentsMargins(desktop ? 0 : 13, desktop ? 0 : 13, desktop ? 0 : 13, desktop ? 0 : 13);
        left->setSpacing(7);
        year = PanelStyle::choiceBox();
        year->setObjectName("calendarYear");
        year->setAccessibleName(QStringLiteral("选择年份"));
        year->setMinimumWidth(94);
        for (int value = 1901; value <= 2099; ++value)
            year->addItem(QStringLiteral("%1 年").arg(value), value);
        month = PanelStyle::choiceBox();
        month->setObjectName("calendarMonth");
        month->setAccessibleName(QStringLiteral("选择月份"));
        month->setMinimumWidth(76);
        for (int value = 1; value <= 12; ++value)
            month->addItem(QStringLiteral("%1 月").arg(value), value);
        holidays = PanelStyle::choiceBox();
        holidays->setObjectName("calendarHolidays");
        holidays->setAccessibleName(QStringLiteral("节假日"));
        holidays->setMinimumWidth(92);
        auto *previous = iconButton(PanelStyle::Glyph::Previous, QStringLiteral("上个月"));
        auto *next = iconButton(PanelStyle::Glyph::Next, QStringLiteral("下个月"));
        auto *today = actionButton(QStringLiteral("今天"));
        today->setProperty("toolBarAction", true);
        connect(year, &QComboBox::activated, this, [this](int index) {
            this->choose(selected.addYears(year->itemData(index).toInt() - selected.year()), false);
        });
        connect(month, &QComboBox::activated, this, [this](int index) {
            this->choose(selected.addMonths(month->itemData(index).toInt() - selected.month()), false);
        });
        connect(holidays, &QComboBox::activated, this, [this](int index) {
            const QDate date = holidays->itemData(index).toDate();
            holidays->setCurrentIndex(0);
            if (date.isValid())
                this->choose(date, false);
        });
        connect(previous, &QToolButton::clicked, this, [this] { this->choose(selected.addMonths(-1), false); });
        connect(next, &QToolButton::clicked, this, [this] { this->choose(selected.addMonths(1), false); });
        connect(today, &QPushButton::clicked, this, [this] { this->choose(QDate::currentDate(), false); });
        toolbar->addWidget(previous);
        toolbar->addWidget(year);
        toolbar->addWidget(month);
        toolbar->addWidget(next);
        if (!desktop)
            separateTools(*toolbar);
        toolbar->addWidget(today);
        toolbar->addWidget(holidays);
        toolbar->addStretch();
        if (desktop)
            for (auto *picker : {year, month, holidays})
                picker->setProperty("deskTransparentControl", true);
        auto *grid = new QGridLayout;
        grid->setSpacing(2);
        left->addLayout(grid, 1);
        for (int column = 0; column < columns; ++column)
        {
            auto *heading = label(weekdays[column], "calendarWeekday");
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
    }

    void showDetails(bool visible)
    {
        detail->setVisible(visible);
        updateGeometry();
    }

    void setTextColor(const DesktopAppearance &appearance)
    {
        QPalette colors = qApp->palette();
        for (const auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
            colors.setColor(role, appearance.text());
        setPalette(colors);
        setStyleSheet(QStringLiteral(
            "QLabel#calendarWeekday,QLabel#calendarDateHeading,QLabel#calendarDetailKey,QLabel#calendarDetailText,"
            "QLabel#calendarDateTile{color:%1;} QLabel#calendarDateTile{background:transparent;}")
                          .arg(appearance.text().name()));
        for (auto *button : toolbar->parentWidget()->findChildren<QToolButton *>())
            button->setIcon(PanelStyle::icon(static_cast<PanelStyle::Glyph>(button->property("calendarGlyph").toInt()),
                                           false, appearance.text()));
        for (auto *cell : cells)
            cell->setTextColor(appearance.textColor);
    }

    void display(QDate date, QDate today)
    {
        if (selected.year() != date.year())
        {
            holidays->clear();
            holidays->addItem(QStringLiteral("节假日"));
            for (const auto &slot : CalendarData::holidays())
                if (slot.first.year() == date.year())
                    holidays->addItem(QString::fromUtf8(slot.name) + QStringLiteral("  ") + slot.first.toString("M/d"),
                                      slot.first);
            if (holidays->count() == 1)
                holidays->addItem(QStringLiteral("暂无本年放假安排"));
        }
        selected = date;
        year->setCurrentIndex(year->findData(date.year()));
        month->setCurrentIndex(month->findData(date.month()));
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
    QComboBox *year = nullptr, *month = nullptr, *holidays = nullptr;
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

class UnlockSurface final : public QFrame
{
  public:
    UnlockSurface()
        : QFrame(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                          Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setObjectName("deskToolBar");
        setProperty("deskTransparentControl", true);
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        // Keep a clickable hit area around the glyph on a Windows layered window.
        painter.fillRect(rect(), QColor(0, 0, 0, 1));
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
        hoverTimer.setInterval(55);
        connect(&hoverTimer, &QTimer::timeout, this, [this] { updateUnlockVisibility(); });
        unlockSurface.setWindowTitle(QStringLiteral("解锁桌面日历"));
        unlockSurface.setAttribute(Qt::WA_ShowWithoutActivating);
        unlockSurface.setAttribute(Qt::WA_QuitOnClose, false);
        auto *layout = new QHBoxLayout(&unlockSurface);
        layout->setContentsMargins(0, 0, 0, 0);
        unlockButton = iconButton(PanelStyle::Glyph::Unlock, QStringLiteral("解锁桌面日历"));
        unlockButton->setToolTip({});
        layout->addWidget(unlockButton);
        unlockSurface.setFixedSize(unlockButton->size());
        connect(unlockButton, &QToolButton::clicked, this, [this] { unlockRequested(); });
        qApp->installEventFilter(this);
    }

    ~DesktopWindow() override
    {
        qApp->removeEventFilter(this);
        if (windowHandle())
            windowHandle()->setTransientParent(nullptr);
    }

    void present(bool locked, const QPoint &position)
    {
        this->locked = locked;
        unlockSurface.hide();
        if (windowFlags().testFlag(Qt::WindowTransparentForInput) != locked)
            setWindowFlag(Qt::WindowTransparentForInput, locked);
        winId();
        windowHandle()->setTransientParent(&owner);
        move(position);
        show();
        placeAboveDesktop();
        if (!zOrderTimer.isActive())
            zOrderTimer.start();
        if (locked)
        {
            hoverTimer.start();
            updateUnlockVisibility();
        }
        else
            hoverTimer.stop();
        update();
    }

    void setAppearance(const DesktopAppearance &value)
    {
        appearance = value;
        unlockButton->setIcon(PanelStyle::icon(PanelStyle::Glyph::Unlock, false, value.text()));
        update();
    }

    std::function<void()> moved;
    std::function<void()> unlockRequested;
    QWidget *lockAnchor = nullptr;

  protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        auto *widget = qobject_cast<QWidget *>(object);
        if (locked || !isVisible() || !widget || widget->window() != this)
            return QWidget::eventFilter(object, event);
        if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick &&
            event->type() != QEvent::MouseMove && event->type() != QEvent::MouseButtonRelease)
            return QWidget::eventFilter(object, event);
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QPoint cursor = mouse->globalPosition().toPoint();
        if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) &&
            mouse->button() == Qt::LeftButton)
        {
            pressedAt = cursor;
            windowAtPress = pos();
            clicked = nullptr;
            for (auto *target = widget; target && target != this; target = target->parentWidget())
                if (qobject_cast<QAbstractButton *>(target) || qobject_cast<QComboBox *>(target))
                {
                    clicked = target;
                    break;
                }
            if (auto *button = qobject_cast<QAbstractButton *>(clicked.data()))
                button->setDown(true);
            grabMouse();
            return true;
        }
        if (!pressedAt)
            return QWidget::eventFilter(object, event);
        if (event->type() == QEvent::MouseMove && mouse->buttons().testFlag(Qt::LeftButton))
        {
            const QPoint distance = cursor - *pressedAt;
            if (distance.manhattanLength() < QApplication::startDragDistance() && !manualMove)
                return true;
            if (!manualMove)
            {
                clearClick();
                releaseMouse();
                if (windowHandle()->startSystemMove())
                {
                    pressedAt.reset();
                    return true;
                }
                manualMove = true;
                grabMouse();
            }
            move(windowAtPress + distance);
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton)
        {
            pressedAt.reset();
            manualMove = false;
            const auto target = clicked;
            clearClick();
            releaseMouse();
            if (target && target->isEnabled() && target->rect().contains(target->mapFromGlobal(cursor)))
            {
                if (auto *button = qobject_cast<QAbstractButton *>(target.data()))
                    button->click();
                else if (auto *combo = qobject_cast<QComboBox *>(target.data()))
                    combo->showPopup();
            }
            return true;
        }
        return QWidget::eventFilter(object, event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        // Windows hit tests layered windows using pixel alpha. Keep even the clear
        // parts of the unlocked calendar draggable at 100% background transparency.
        if (!locked)
            painter.fillRect(rect(), QColor(0, 0, 0, 1));
        paintBackground(painter, rect(), appearance);
    }

    void moveEvent(QMoveEvent *) override
    {
        if (moved)
            moved();
    }

    void hideEvent(QHideEvent *event) override
    {
        zOrderTimer.stop();
        hoverTimer.stop();
        unlockSurface.hide();
        if (mouseGrabber() == this)
            releaseMouse();
        pressedAt.reset();
        manualMove = false;
        clearClick();
        QWidget::hideEvent(event);
    }

  private:
    void clearClick()
    {
        if (auto *button = qobject_cast<QAbstractButton *>(clicked.data()))
            button->setDown(false);
        clicked = nullptr;
    }

    void updateUnlockVisibility()
    {
        const QRect bounds(mapToGlobal(QPoint()), size());
        if (!locked || !isVisible() || !lockAnchor || !bounds.contains(QCursor::pos()))
        {
            unlockSurface.hide();
            return;
        }
        POINT cursor{};
        GetCursorPos(&cursor);
        const HWND underneath = GetAncestor(WindowFromPoint(cursor), GA_ROOT);
        const HWND popup = reinterpret_cast<HWND>(unlockSurface.effectiveWinId());
        // A foreground application may cover the calendar. Reveal the control only
        // over the exposed desktop or over the control itself.
        if (!underneath || (underneath != popup && underneath != GetShellWindow() &&
                            !FindWindowExW(underneath, nullptr, L"SHELLDLL_DefView", nullptr)))
        {
            unlockSurface.hide();
            return;
        }
        const QPoint position = lockAnchor->mapToGlobal(QPoint{});
        if (!unlockSurface.isVisible())
        {
            unlockSurface.winId();
            unlockSurface.windowHandle()->setTransientParent(windowHandle());
            unlockSurface.move(position);
            unlockSurface.show();
        }
        else if (unlockSurface.pos() != position)
            unlockSurface.move(position);
    }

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
    UnlockSurface unlockSurface;
    QToolButton *unlockButton = nullptr;
    QTimer zOrderTimer, hoverTimer;
    DesktopAppearance appearance;
    QPointer<QWidget> clicked;
    std::optional<QPoint> pressedAt;
    QPoint windowAtPress;
    bool locked = false, manualMove = false;
};

class AppearancePreview final : public QWidget
{
  public:
    explicit AppearancePreview(const DesktopAppearance &appearance) : appearance(appearance)
    {
        setFixedHeight(88);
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
        paintBackground(p, rect(), appearance);
        p.setPen(appearance.text());
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("桌面日历"));
    }

  private:
    const DesktopAppearance &appearance;
};

class ColorField final : public QWidget
{
  public:
    enum class Use { Background, Text };

    ColorField(const QString &name, QColor value, Use use,
               const std::function<void(const QColor &)> &changed)
        : value(value), use(use), changed(changed)
    {
        auto *form = new QVBoxLayout(this);
        form->setContentsMargins(0, 0, 0, 0);
        form->setSpacing(5);
        auto *row = new QHBoxLayout;
        row->setSpacing(6);
        form->addLayout(row);
        row->addWidget(label(name));
        sample = new QFrame;
        sample->setFixedSize(24, 24);
        row->addStretch();
        row->addWidget(sample);
        field = new QLineEdit;
        field->setProperty("searchField", true);
        field->setAccessibleName(name);
        field->setPlaceholderText(QStringLiteral("跟随主题"));
        field->setMaxLength(7);
        field->setFixedWidth(99);
        field->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#?[0-9A-Fa-f]{6}")), field));
        row->addWidget(field);
        reset = actionButton(QStringLiteral("恢复"));
        reset->setAccessibleName(name + QStringLiteral("恢复主题"));
        row->addWidget(reset);
        connect(field, &QLineEdit::textChanged, this, [this](const QString &text) {
            if (field->hasAcceptableInput())
                apply(QColor(text.startsWith('#') ? text : QStringLiteral("#") + text), false);
        });
        connect(field, &QLineEdit::editingFinished, this, [this] { updateField(); });
        connect(reset, &QPushButton::clicked, this, [this] { apply({}); });

        auto *presets = new QHBoxLayout;
        presets->setSpacing(6);
        form->addLayout(presets);
        struct Preset { const char *name; const char *hex; };
        static constexpr Preset backgrounds[]{
            {"午夜蓝", "#182641"}, {"深丁香", "#302A51"}, {"松影青", "#193F44"},
            {"雾蓝", "#EDF4FF"}, {"薄荷霜", "#E7F6F1"}, {"浅藤紫", "#F1EBFF"}
        };
        static constexpr Preset foregrounds[]{
            {"墨蓝", "#172A49"}, {"深青", "#224745"}, {"冰白", "#F2F7FF"},
            {"冰河蓝", "#BBD7FF"}, {"薄荷白", "#BCEFE1"}, {"浅薰衣草", "#DDCDFF"}
        };
        for (const auto &preset : use == Use::Background ? backgrounds : foregrounds)
        {
            const QColor color(preset.hex);
            auto *button = new QToolButton;
            button->setFixedSize(24, 24);
            button->setAccessibleName(name + QStringLiteral(" ") + color.name().toUpper());
            button->setToolTip(QString::fromUtf8(preset.name) + QStringLiteral(" · ") + color.name().toUpper());
            button->setCursor(Qt::PointingHandCursor);
            button->setStyleSheet(QStringLiteral("QToolButton{background:%1;border:1px solid palette(mid);border-radius:7px;}"
                                                  "QToolButton:hover,QToolButton:focus{border:2px solid palette(link);}")
                                      .arg(color.name()));
            connect(button, &QToolButton::clicked, this, [this, color] { apply(color); });
            presets->addWidget(button);
        }
        presets->addStretch();
        updateField();
    }

    void updateField()
    {
        const QSignalBlocker block(field);
        field->setText(value.isValid() ? value.name().toUpper() : QString{});
        updateSample();
    }

  private:
    void apply(const QColor &color, bool normalize = true)
    {
        value = color;
        if (normalize)
            updateField();
        else
            updateSample();
        changed(value);
    }

    void updateSample()
    {
        const DesktopAppearance defaults;
        const QColor shown = value.isValid() ? value : use == Use::Background ? defaults.background() : defaults.text();
        sample->setStyleSheet(QStringLiteral("background:%1;border:1px solid palette(mid);border-radius:6px;")
                                  .arg(shown.name()));
        reset->setEnabled(value.isValid());
    }

    QColor value;
    Use use;
    std::function<void(const QColor &)> changed;
    QLineEdit *field = nullptr;
    QFrame *sample = nullptr;
    QPushButton *reset = nullptr;
};

class AppearancePanel final : public QFrame
{
  public:
    explicit AppearancePanel(QWidget &calendar)
        : QFrame(&calendar, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint), calendar(calendar)
    {
        setObjectName("calendarAppearancePanel");
        setAccessibleName(QStringLiteral("桌面外观"));
        setWindowTitle(QStringLiteral("桌面外观"));
        setAttribute(Qt::WA_QuitOnClose, false);
        PanelStyle::roundWindow(*this, 14);
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        connect(escape, &QShortcut::activated, this, &QWidget::hide);
        calendar.installEventFilter(this);
    }

    void showBesideCalendar()
    {
        const auto handle = reinterpret_cast<HWND>(winId());
        const auto owner = reinterpret_cast<HWND>(calendar.winId());
        windowHandle()->setTransientParent(calendar.windowHandle());
        if (GetWindow(handle, GW_OWNER) != owner)
            SetWindowLongPtrW(handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
        placeBesideCalendar();
        show();
        raise();
        activateWindow();
    }

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == &calendar && isVisible())
        {
            if (event->type() == QEvent::Move || event->type() == QEvent::Resize)
                placeBesideCalendar();
            else if (event->type() == QEvent::Hide ||
                     (event->type() == QEvent::WindowStateChange && calendar.isMinimized()))
                hide();
        }
        return QFrame::eventFilter(watched, event);
    }

  private:
    void placeBesideCalendar()
    {
        const QRect anchor = calendar.frameGeometry().adjusted(PanelStyle::panelShadowMargin,
                                                                PanelStyle::panelShadowMargin,
                                                               -PanelStyle::panelShadowMargin,
                                                               -PanelStyle::panelShadowMargin);
        const QRect work = calendar.screen()->availableGeometry().adjusted(4, 4, -4, -4);
        const QSize panel = sizeHint().expandedTo(minimumSizeHint()).expandedTo(minimumSize()).boundedTo(work.size());
        constexpr int gap = 7;
        const int right = work.right() - anchor.right() - gap;
        const int left = anchor.left() - work.left() - gap;
        const bool rightSide = right >= panel.width() || (left < panel.width() && right >= left);
        const int x = rightSide ? anchor.right() + gap : anchor.left() - gap - panel.width();
        setGeometry(qBound(work.left(), x, work.right() - panel.width() + 1),
                    qBound(work.top(), anchor.top(), work.bottom() - panel.height() + 1),
                    panel.width(), panel.height());
    }

    QWidget &calendar;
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
        appearance.transparency = qBound(0, settings.value("desktop/transparency", 0).toInt(), 100);
        appearance.backgroundColor = QColor(settings.value("desktop/backgroundColor").toString());
        appearance.textColor = QColor(settings.value("desktop/textColor").toString());
        appearance.image.load(backgroundPath);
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
        layout->addWidget(titleBar(QStringLiteral("日历")));
        view = new CalendarView(false, [this](QDate date, bool focus) { select(date, focus ? view : nullptr); });
        layout->addWidget(view);
        details = PanelStyle::toggle(QStringLiteral("显示详细信息"));
        details->setObjectName("calendarShowDetails");
        details->setAccessibleName(QStringLiteral("显示详细信息"));
        details->setChecked(showDetails);
        connect(details, &QCheckBox::toggled, &main, [this](bool enabled) { setDetails(enabled); });
        separateTools(*view->toolbar);
        view->toolbar->addWidget(label(QStringLiteral("详情")));
        view->toolbar->addWidget(details);
        auto *appearanceButton = actionButton(QStringLiteral("桌面外观"), "calendarAppearance");
        appearanceButton->setProperty("toolBarAction", true);
        connect(appearanceButton, &QPushButton::clicked, &main, [this] { editAppearance(); });
        view->toolbar->addWidget(appearanceButton);
        send = actionButton({}, "accent");
        connect(send, &QPushButton::clicked, &main, [this] { setDesktop(!desktopEnabled); });
        view->toolbar->addWidget(send);

        auto *desktopLayout = new QVBoxLayout(&desktop);
        desktopLayout->setContentsMargins(4, 5, 4, 4);
        desktopView = new CalendarView(true, [this](QDate date, bool) { select(date); });
        desktopLayout->addWidget(desktopView);
        lock = iconButton(PanelStyle::Glyph::Lock, QStringLiteral("锁定桌面日历"));
        lock->setToolTip({});
        auto lockSize = lock->sizePolicy();
        lockSize.setRetainSizeWhenHidden(true);
        lock->setSizePolicy(lockSize);
        connect(lock, &QToolButton::clicked, &main, [this] { setLocked(true); });
        desktopView->toolbar->addWidget(lock);
        desktop.lockAnchor = lock;
        desktop.unlockRequested = [this] { setLocked(false); };
        applyAppearance();
        connect(qApp, &QApplication::paletteChanged, &main, [this] { applyAppearance(); });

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
        lock->setVisible(!locked);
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

    void applyAppearance()
    {
        desktop.setAppearance(appearance);
        desktopView->setTextColor(appearance);
        if (appearancePreview)
            appearancePreview->update();
        if (removeImage)
            removeImage->setEnabled(!appearance.image.isNull());
    }

    void setAppearanceColor(QColor &target, const QString &key, const QColor &color)
    {
        target = color;
        if (color.isValid())
            settings.setValue(key, color.name());
        else
            settings.remove(key);
        applyAppearance();
    }

    void selectBackgroundImage()
    {
        appearancePanel->hide();
        const auto reopen = qScopeGuard([this] { appearancePanel->showBesideCalendar(); });
        const QString path = QFileDialog::getOpenFileName(&main, QStringLiteral("选择背景图"),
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
            PanelStyle::information(&main, QStringLiteral("无法读取背景图"), reader.errorString());
            return;
        }
        QSaveFile output(backgroundPath);
        if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG") || !output.commit())
        {
            PanelStyle::information(&main, QStringLiteral("桌面外观"), QStringLiteral("无法保存背景图。"));
            return;
        }
        appearance.image = image;
        applyAppearance();
    }

    void buildAppearancePanel()
    {
        appearancePanel = new AppearancePanel(main);
        auto *layout = new QVBoxLayout(appearancePanel);
        layout->setContentsMargins(15, 12, 15, 15);
        layout->setSpacing(8);
        auto *header = new QHBoxLayout;
        header->addWidget(label(QStringLiteral("桌面外观"), "section"));
        header->addStretch();
        auto *close = iconButton(PanelStyle::Glyph::Close, QStringLiteral("关闭桌面外观"));
        close->setFixedSize(29, 29);
        header->addWidget(close);
        layout->addLayout(header);
        connect(close, &QToolButton::clicked, appearancePanel, &QWidget::hide);

        appearancePreview = new AppearancePreview(appearance);
        layout->addWidget(appearancePreview);
        auto *background = new ColorField(QStringLiteral("背景色"), appearance.backgroundColor, ColorField::Use::Background,
                                          [this](const QColor &color) {
            setAppearanceColor(appearance.backgroundColor, "desktop/backgroundColor", color);
        });
        layout->addWidget(background);
        auto *tools = new QHBoxLayout;
        tools->addWidget(label(QStringLiteral("背景图")));
        tools->addStretch();
        auto *choose = actionButton(QStringLiteral("选择图片"), "calendarChooseImage");
        removeImage = actionButton(QStringLiteral("清除图片"));
        tools->addWidget(choose);
        tools->addWidget(removeImage);
        layout->addLayout(tools);
        connect(choose, &QPushButton::clicked, appearancePanel, [this] { selectBackgroundImage(); });
        connect(removeImage, &QPushButton::clicked, appearancePanel, [this] {
            if (QFile::exists(backgroundPath) && !QFile::remove(backgroundPath))
            {
                appearancePanel->hide();
                PanelStyle::information(&main, QStringLiteral("桌面外观"), QStringLiteral("无法移除已保存的背景图。"));
                appearancePanel->showBesideCalendar();
                return;
            }
            appearance.image = {};
            applyAppearance();
        });

        auto *ink = new ColorField(QStringLiteral("文字颜色"), appearance.textColor, ColorField::Use::Text,
                                   [this](const QColor &color) {
            setAppearanceColor(appearance.textColor, "desktop/textColor", color);
        });
        layout->addWidget(ink);
        auto *transparencyTitle = new QHBoxLayout;
        transparencyTitle->addWidget(label(QStringLiteral("背景透明度")));
        transparencyTitle->addStretch();
        auto *value = label(QStringLiteral("%1%").arg(appearance.transparency), "muted");
        transparencyTitle->addWidget(value);
        layout->addLayout(transparencyTitle);
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setObjectName("calendarTransparency");
        slider->setAccessibleName(QStringLiteral("背景透明度"));
        slider->setRange(0, 100);
        slider->setValue(appearance.transparency);
        layout->addWidget(slider);
        connect(slider, &QSlider::valueChanged, appearancePanel, [this, value](int amount) {
            appearance.transparency = amount;
            settings.setValue("desktop/transparency", amount);
            value->setText(QStringLiteral("%1%").arg(amount));
            applyAppearance();
        });
        connect(qApp, &QApplication::paletteChanged, appearancePanel, [background, ink] {
            background->updateField();
            ink->updateField();
        });
        appearancePanel->setMinimumWidth(328);
        removeImage->setEnabled(!appearance.image.isNull());
    }

    void editAppearance()
    {
        if (!appearancePanel)
            buildAppearancePanel();
        if (appearancePanel->isVisible())
            appearancePanel->hide();
        else
            appearancePanel->showBesideCalendar();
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
    DesktopAppearance appearance;
    QDate selected, today;
    QTimer clock, positionWrite;
    QSystemTrayIcon tray;
    QMenu *trayMenu = nullptr, *positionMenu = nullptr;
    QAction *lockAction = nullptr, *resetAction = nullptr, *removeAction = nullptr;
    CalendarView *view = nullptr, *desktopView = nullptr;
    AppearancePanel *appearancePanel = nullptr;
    AppearancePreview *appearancePreview = nullptr;
    QPushButton *removeImage = nullptr;
    QPushButton *send = nullptr;
    QToolButton *lock = nullptr;
    QCheckBox *details = nullptr;
    bool locked = false, desktopEnabled = false, showDetails = true, placing = false;
};

void applyTheme(bool dark)
{
    PanelStyle::setTheme(dark);
    const auto palette = qApp->palette();
    const QColor muted = palette.color(QPalette::PlaceholderText);
    qApp->setStyleSheet(PanelStyle::stylesheet() + QStringLiteral(R"(
QLabel#calendarTitle { font-size: 16px; font-weight: 650; padding-left: 12px; }
QLabel#calendarWeekday, QLabel#calendarDateHeading { font-weight: 600; }
QLabel#calendarDetailKey { color: %1; font-size: 12px; }
QLabel#calendarDetailText { font-size: 12px; }
QLabel#calendarDateTile { color: white; background: #3269d2; border-radius: 12px; font-size: 38px; font-weight: 650; }
)").arg(muted.name()));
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
