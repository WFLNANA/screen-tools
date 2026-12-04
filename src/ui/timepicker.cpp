#include "panelstyle.h"

namespace PanelStyle
{
namespace
{
class MonthGrid final : public QWidget
{
    enum class Mode { Days, Months, Years };
    const QDate minimum, maximum;
    QDate selected, page;
    Mode mode = Mode::Days;
    QStackedWidget *stack = new QStackedWidget;
    QToolButton *prev, *year, *month, *next;
    QList<QToolButton *> days, choices;

    static QToolButton *button(QString name)
    {
        auto *b = new QToolButton;
        b->setObjectName("calendarCell");
        b->setAccessibleName(name);
        b->setCursor(Qt::PointingHandCursor);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        b->setFocusPolicy(Qt::StrongFocus);
        return b;
    }
    int firstYear() const { return page.year() - (page.year() - 1) % 12; }
    QDate shifted(int n) const
    {
        if (mode == Mode::Years)
            return page.addYears(12 * n);
        return mode == Mode::Months ? page.addYears(n) : page.addMonths(n);
    }
    void render()
    {
        year->setText(QString::number(page.year()) + " 年");
        month->setText(QString::number(page.month()) + " 月");
        prev->setEnabled(shifted(-1).year() >= minimum.year() &&
                         (mode != Mode::Days || shifted(-1).addMonths(1) > minimum));
        next->setEnabled(shifted(1).year() <= maximum.year() &&
                         (mode != Mode::Days || shifted(1) <= maximum));
        if (mode == Mode::Years)
        {
            prev->setEnabled(firstYear() > minimum.year());
            next->setEnabled(firstYear() + 12 <= maximum.year());
        }
        stack->setCurrentIndex(mode == Mode::Days ? 0 : 1);
        if (mode != Mode::Days)
        {
            for (int i = 0; i < choices.size(); ++i)
            {
                auto *b = choices[i];
                const bool years = mode == Mode::Years;
                const int value = years ? firstYear() + i : i + 1;
                b->setText(QString::number(value) + (years ? " 年" : " 月"));
                b->setAccessibleName(b->text());
                const QDate start(years ? value : page.year(), years ? 1 : value, 1);
                const QDate end = years ? start.addYears(1) : start.addMonths(1);
                b->setEnabled(start <= maximum && end > minimum);
                b->setChecked(value == (years ? page.year() : page.month()));
            }
            return;
        }
        const QDate first = page.addDays(1 - page.dayOfWeek());
        for (int i = 0; i < days.size(); ++i)
        {
            auto *b = days[i];
            const QDate day = first.addDays(i);
            b->setProperty("date", day);
            b->setText(QString::number(day.day()));
            b->setAccessibleName(day.toString(Qt::ISODate));
            b->setProperty("adjacent", day.month() != page.month());
            b->setProperty("today", day == QDate::currentDate());
            b->setEnabled(day >= minimum && day <= maximum);
            b->setChecked(day == selected);
            b->style()->unpolish(b);
            b->style()->polish(b);
        }
    }
    void showDate(QDate date)
    {
        date = qBound(minimum, date, maximum);
        page = QDate(date.year(), date.month(), 1);
        render();
    }

  public:
    explicit MonthGrid(const QDateTimeEdit &editor)
        : minimum(editor.minimumDate()), maximum(editor.maximumDate()), selected(editor.date())
    {
        setAccessibleName("日期");
        setMinimumSize(272, 225);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        auto *nav = new QHBoxLayout;
        nav->setSpacing(3);
        prev = button("上一页");
        prev->setText("‹");
        year = button("选择年份");
        month = button("选择月份");
        next = button("下一页");
        next->setText("›");
        for (auto *b : {prev, year, month, next})
        {
            b->setObjectName("calendarHeader");
            b->setFixedHeight(30);
            nav->addWidget(b, b == year || b == month ? 2 : 1);
        }
        layout->addLayout(nav);
        layout->addWidget(stack);
        auto *calendar = new QWidget;
        auto *grid = new QGridLayout(calendar);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(2);
        const QString week = QStringLiteral("一二三四五六日");
        for (int col = 0; col < 7; ++col)
        {
            auto *label = new QLabel(QString(week[col]));
            label->setObjectName("muted");
            label->setAlignment(Qt::AlignCenter);
            grid->addWidget(label, 0, col);
        }
        for (int i = 0; i < 42; ++i)
        {
            auto *b = button({});
            b->setCheckable(true);
            days.append(b);
            grid->addWidget(b, 1 + i / 7, i % 7);
            connect(b, &QToolButton::clicked, this, [this, b] {
                selected = b->property("date").toDate();
                showDate(selected);
            });
        }
        stack->addWidget(calendar);
        auto *chooser = new QWidget;
        auto *options = new QGridLayout(chooser);
        options->setContentsMargins(0, 2, 0, 0);
        options->setSpacing(4);
        for (int i = 0; i < 12; ++i)
        {
            auto *b = button({});
            b->setCheckable(true);
            choices.append(b);
            options->addWidget(b, i / 3, i % 3);
            connect(b, &QToolButton::clicked, this, [this, i] {
                const bool years = mode == Mode::Years;
                QDate target(years ? firstYear() + i : page.year(), years ? page.month() : i + 1, 1);
                mode = years ? Mode::Months : Mode::Days;
                showDate(target);
            });
        }
        stack->addWidget(chooser);
        connect(year, &QToolButton::clicked, this, [this] {
            mode = mode == Mode::Years ? Mode::Days : Mode::Years;
            render();
        });
        connect(month, &QToolButton::clicked, this, [this] {
            mode = mode == Mode::Months ? Mode::Days : Mode::Months;
            render();
        });
        connect(prev, &QToolButton::clicked, this, [this] { showDate(shifted(-1)); });
        connect(next, &QToolButton::clicked, this, [this] { showDate(shifted(1)); });
        showDate(selected);
    }
    QDate selectedDate() const { return selected; }
};

class TimeButton final : public QToolButton
{
    QDateTimeEdit *editor;

    void position()
    {
        move(editor->width() - width() - 6, (editor->height() - height()) / 2);
    }

    QListWidget *numberColumn(QHBoxLayout *row, QString title, int count, int selected)
    {
        auto *column = new QVBoxLayout;
        column->setSpacing(4);
        auto *label = new QLabel(title);
        label->setObjectName("muted");
        label->setAlignment(Qt::AlignCenter);
        column->addWidget(label);
        auto *list = new QListWidget;
        list->setProperty("deskMotionRows", true);
        list->setAccessibleName(title);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
        list->setFixedWidth(72);
        list->setFixedHeight(166);
        for (int n = 0; n < count; ++n)
        {
            auto *item = new QListWidgetItem(QString("%1").arg(n, 2, 10, QChar('0')), list);
            item->setTextAlignment(Qt::AlignCenter);
            item->setSizeHint({54, 32});
        }
        list->setCurrentRow(selected);
        column->addWidget(list);
        column->setAlignment(Qt::AlignTop);
        row->addLayout(column);
        return list;
    }

    void openPicker()
    {
        auto *screen = controlScreen(*this);
        auto *popup = new QWidget(editor, Qt::Popup | Qt::NoDropShadowWindowHint);
        popup->setScreen(screen);
        popup->setObjectName("timePopup");
        popup->setAccessibleName("选择日期与时间");
        popup->setAttribute(Qt::WA_DeleteOnClose);
        popup->setAttribute(Qt::WA_NoMouseReplay);
        roundWindow(*popup, 14);
        popup->setStyleSheet(stylesheet() + QStringLiteral(R"(
            QWidget#timePopup{background:transparent;}
            QListWidget{background:palette(alternate-base);color:palette(text);border:0;border-radius:9px;outline:0;padding:3px;}
            QListWidget::item{border:0;border-radius:7px;}
            QListWidget::item:selected{background:palette(highlight);color:palette(highlighted-text);}
            QToolButton#calendarCell,QToolButton#calendarHeader{background:transparent;color:palette(text);border-radius:7px;padding:0 2px;}
            QToolButton#calendarHeader{background:palette(alternate-base);font-weight:600;}
            QToolButton#calendarCell[adjacent="true"]{color:palette(placeholder-text);}
            QToolButton#calendarCell[today="true"]:!checked{background:palette(midlight);color:palette(link);font-weight:600;}
            QToolButton#calendarCell:checked{background:palette(highlight);color:palette(highlighted-text);}
            QToolButton#calendarCell:disabled,QToolButton#calendarHeader:disabled{color:palette(mid);}
            QListWidget QScrollBar:vertical{width:4px;background:transparent;}
        )"));
        auto *box = new QVBoxLayout(popup);
        box->setContentsMargins(16, 14, 16, 14);
        box->setSpacing(12);
        auto *contents = new QWidget;
        auto *row = new QHBoxLayout(contents);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(8);
        MonthGrid *calendar = nullptr;
        if (editor->displayedSections().testFlag(QDateTimeEdit::DaySection))
        {
            calendar = new MonthGrid(*editor);
            row->addWidget(calendar);
        }
        auto *hours = numberColumn(row, "时", 24, editor->time().hour());
        auto *minutes = numberColumn(row, "分", 60, editor->time().minute());
        auto *seconds = editor->displayedSections().testFlag(QDateTimeEdit::SecondSection)
                            ? numberColumn(row, "秒", 60, editor->time().second())
                            : nullptr;
        // Keep the action row reachable even when the available side is smaller than the calendar.
        auto *scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        scroll->setWidgetResizable(true);
        scroll->setWidget(contents);
        contents->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        box->addWidget(scroll, 1);
        auto *actions = new QHBoxLayout;
        actions->addStretch();
        auto *cancel = new QPushButton("取消");
        auto *accept = new QPushButton("确定");
        accept->setObjectName("accent");
        actions->addWidget(cancel);
        actions->addWidget(accept);
        box->addLayout(actions);
        connect(cancel, &QPushButton::clicked, popup, &QWidget::close);
        connect(accept, &QPushButton::clicked, popup, [this, popup, calendar, hours, minutes, seconds] {
            auto value = editor->dateTime();
            if (calendar)
                value.setDate(calendar->selectedDate());
            value.setTime(QTime(hours->currentRow(), minutes->currentRow(), seconds ? seconds->currentRow() : 0));
            editor->setDateTime(value);
            popup->close();
            editor->setFocus(Qt::OtherFocusReason);
        });
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), popup);
        connect(escape, &QShortcut::activated, popup, &QWidget::close);
        popup->ensurePolished();
        const auto margins = box->contentsMargins();
        const QSize body = contents->sizeHint();
        const QSize footer = actions->sizeHint();
        QSize desired = QSize(qMax(body.width(), footer.width()), body.height() + box->spacing() + footer.height())
                        .grownBy(margins);
        QRect bounds = controlPopupBounds(*editor, desired, *screen);
        if (bounds.height() < desired.height())
        {
            desired.rwidth() += scroll->verticalScrollBar()->sizeHint().width();
            bounds = controlPopupBounds(*editor, desired, *screen);
        }
        popup->setGeometry(bounds);
        popup->show();
        hours->scrollToItem(hours->currentItem(), QAbstractItemView::PositionAtCenter);
        minutes->scrollToItem(minutes->currentItem(), QAbstractItemView::PositionAtCenter);
        if (seconds)
            seconds->scrollToItem(seconds->currentItem(), QAbstractItemView::PositionAtCenter);
        hours->setFocus(Qt::PopupFocusReason);
    }

  public:
    explicit TimeButton(QDateTimeEdit *edit) : QToolButton(edit), editor(edit)
    {
        setAccessibleName("选择时间");
        setObjectName("timePickerButton");
        setCursor(Qt::PointingHandCursor);
        setFixedSize(26, 26);
        setFocusPolicy(Qt::StrongFocus);
        editor->installEventFilter(this);
        position();
        connect(this, &QToolButton::clicked, this, &TimeButton::openPicker);
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Show)
            position();
        return false;
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(tokens().hudSurface);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1), 7, 7);
        p.setPen(QPen(tokens().hudInk, 1.5, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(13,13), 6.2, 6.2);
        p.drawPolyline(QPolygonF{{13,9},{13,13},{16,15}});
    }
};
}

void styleTimeEditor(QDateTimeEdit *editor)
{
    editor->setButtonSymbols(QAbstractSpinBox::NoButtons);
    editor->setMinimumHeight(36);
    editor->setStyleSheet(fieldStylesheet() + QStringLiteral(
        "QDateTimeEdit{padding:3px 36px 3px 10px;font-family:'Segoe UI';font-size:14px;}"));
    new TimeButton(editor);
}
}
