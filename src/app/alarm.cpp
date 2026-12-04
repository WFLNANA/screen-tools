#include "alarm.h"
#include "ui/panelstyle.h"
#include <QAccessible>
#include <QtMath>
#include <algorithm>
#include <array>
#include <windows.h>

namespace
{
constexpr auto alarmKey = "toolbox/alarms";

struct Reminder
{
    QUuid id;
    QDateTime due;
    QString title;
    bool countdown;
};

QString localDay(const QDate &date)
{
    const auto today = QDate::currentDate();
    if (date == today)
        return "今天";
    if (date == today.addDays(1))
        return "明天";
    return date.toString(date.year() == today.year() ? "M 月 d 日" : "yyyy-MM-dd");
}

QString localTime(const QDateTime &time)
{
    const auto local = time.toLocalTime();
    return localDay(local.date()) + " " + local.toString("HH:mm:ss");
}

QString reminderMode(const Reminder &reminder)
{
    return reminder.countdown ? "倒计时" : "指定时间";
}

QString remainingTime(qint64 seconds)
{
    return QStringLiteral("%1:%2:%3")
        .arg(seconds / 3600, 2, 10, QChar('0'))
        .arg(seconds / 60 % 60, 2, 10, QChar('0'))
        .arg(seconds % 60, 2, 10, QChar('0'));
}

QLabel *label(const QString &text, const char *role = "")
{
    auto *result = new QLabel(text);
    result->setObjectName(role);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}

QPushButton *action(const QString &text)
{
    auto *button = new QPushButton(text);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

class AlarmDial final : public QWidget
{
    QTime time;

  public:
    AlarmDial() { setFixedSize(64, 64); }

    void setTime(const QTime &value)
    {
        if (time != value)
        {
            time = value;
            update();
        }
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto &theme = PanelStyle::tokens();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width() / 2.0, height() / 2.0);
        painter.scale(width() / 68.0, height() / 68.0);
        painter.setPen(QPen(theme.divider, 1));
        painter.setBrush(theme.surface);
        painter.drawEllipse(QPointF(), 32, 32);
        for (int mark = 0; mark < 12; ++mark)
        {
            const bool major = mark % 3 == 0;
            const auto angle = qDegreesToRadians(mark * 30.0);
            const QPointF direction(qSin(angle), -qCos(angle));
            painter.setPen(QPen(major ? theme.link : theme.placeholder,
                                major ? 1.6 : 1.2, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(direction * (major ? 23 : 26), direction * 28);
        }
        if (time.isValid())
        {
            const auto hand = [&painter](qreal angle, qreal length, const QColor &color, qreal width) {
                const auto radians = qDegreesToRadians(angle);
                painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(QPointF(), QPointF(qSin(radians), -qCos(radians)) * length);
            };
            hand((time.hour() % 12 + time.minute() / 60.0) * 30, 13, theme.text, 2.7);
            hand(time.minute() * 6.0 + time.second() / 10.0, 20, theme.link, 2.0);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(time.isValid() ? theme.link : theme.placeholder);
        painter.drawEllipse(QPointF(), 2.4, 2.4);
    }
};

class DurationPart final : public QSpinBox
{
  protected:
    QString textFromValue(int value) const override
    {
        return QStringLiteral("%1").arg(value, 2, 10, QChar('0'));
    }

    void paintEvent(QPaintEvent *event) override
    {
        QSpinBox::paintEvent(event);
        QStyleOptionSpinBox option;
        initStyleOption(&option);
        const auto &theme = PanelStyle::tokens();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto chevron = [&](QStyle::SubControl control, StepEnabledFlag step, qreal direction) {
            const QRect button = style()->subControlRect(QStyle::CC_SpinBox, &option, control, this);
            const QPointF center = QRectF(button).center();
            const auto ink = isEnabled() && option.stepEnabled.testFlag(step) ? theme.iconInk : theme.controlDisabledInk;
            painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(QPolygonF{center + QPointF(-3, direction * 1.5),
                                           center + QPointF(0, -direction * 1.5),
                                           center + QPointF(3, direction * 1.5)});
        };
        chevron(QStyle::SC_SpinBoxUp, StepUpEnabled, 1);
        chevron(QStyle::SC_SpinBoxDown, StepDownEnabled, -1);
    }
};

class ReminderTitle final : public QLabel
{
    QString name;
    const bool twoLines;

    void fit()
    {
        const int width = contentsRect().width();
        if (width <= 0)
            return;
        QFontMetrics metrics(font());
        if (!twoLines || metrics.horizontalAdvance(name) <= width)
        {
            setText(metrics.elidedText(name, Qt::ElideRight, width));
            return;
        }
        QTextLayout layout(name, font());
        QTextOption wrap;
        wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(wrap);
        layout.beginLayout();
        auto line = layout.createLine();
        line.setLineWidth(width);
        const int length = line.textLength();
        layout.endLayout();
        setText(name.left(length).trimmed() + '\n' + metrics.elidedText(name.mid(length).trimmed(), Qt::ElideRight, width));
    }

  public:
    explicit ReminderTitle(const char *role, bool wrap = false) : twoLines(wrap)
    {
        setObjectName(role);
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setProperty("deskAllowTooltip", true);
    }

    void setName(const QString &value)
    {
        name = value.simplified();
        setAccessibleName(name);
        setToolTip(name);
        fit();
    }

  protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        fit();
    }
    void changeEvent(QEvent *event) override
    {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange)
            fit();
    }
};

class ReminderList final : public QScrollArea
{
    QVBoxLayout *rows;
    const bool arrival;

  public:
    explicit ReminderList(bool arrived = false) : arrival(arrived)
    {
        setAccessibleName(arrival ? "已到时间的提醒" : "其他待提醒事项");
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        auto *body = new QWidget;
        rows = new QVBoxLayout(body);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(PanelStyle::textGap);
        rows->setAlignment(Qt::AlignTop);
        setWidget(body);
        body->setAutoFillBackground(false);
        viewport()->setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
    }

    void append(const Reminder &reminder, QPushButton *cancel = nullptr)
    {
        auto *row = new QFrame;
        row->setObjectName("alarmRow");
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(12, 6, 8, 6);
        line->setSpacing(PanelStyle::controlGap);
        auto *copy = new QVBoxLayout;
        copy->setSpacing(2);
        auto *title = new ReminderTitle(arrival ? "alarmArrivalName" : "alarmRowName", arrival);
        title->setName(reminder.title);
        copy->addWidget(title);
        copy->addWidget(label(reminderMode(reminder) + " · " + localTime(reminder.due), "muted"));
        line->addLayout(copy, 1);
        if (cancel)
            line->addWidget(cancel);
        row->setMinimumHeight(arrival ? 62 : 48);
        rows->addWidget(row);
    }

    int count() const { return rows->count(); }

    void fitHeight(int limit)
    {
        int desired = qMax(0, count() - 1) * rows->spacing();
        for (int i = 0; i < count(); ++i)
        {
            const auto *row = rows->itemAt(i)->widget();
            desired += qMax(row->minimumHeight(), row->sizeHint().height());
        }
        setFixedHeight(qMin(limit, desired));
        const bool scrollable = desired > limit;
        setVerticalScrollBarPolicy(scrollable ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
        setFocusPolicy(arrival && scrollable ? Qt::StrongFocus : Qt::NoFocus);
        setVisible(count() > 0);
    }

    void clear()
    {
        while (auto *item = rows->takeAt(0))
        {
            item->widget()->hide();
            item->widget()->deleteLater();
            delete item;
        }
    }
};

class AlarmAlert final : public QDialog
{
    QLabel *mark = new QLabel;
    QLabel *count = label({}, "alarmCount");
    QToolButton *closeAlert = new QToolButton;
    QPushButton *dismiss = action("知道了");
    ReminderList *entries = new ReminderList(true);
    QHBoxLayout *heading = new QHBoxLayout;

  public:
    AlarmAlert() : QDialog(nullptr, Qt::Window | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint)
    {
        setObjectName("panel");
        setWindowTitle("简助手闹钟");
        setAttribute(Qt::WA_ShowWithoutActivating);
        PanelStyle::roundWindow(*this, PanelStyle::tokens().radiusPanel);

        constexpr int shadow = PanelStyle::panelShadowMargin;
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(shadow + 16, shadow + 16, shadow + 16, shadow + 14);
        layout->setSpacing(PanelStyle::cardGap);
        mark->setFixedSize(36, 36);
        heading->setSpacing(10);
        heading->addWidget(mark);
        heading->addWidget(label("提醒时间到", "featureName"), 1);
        heading->addWidget(count);
        closeAlert->setObjectName("closeWindow");
        closeAlert->setAccessibleName("关闭提醒弹窗");
        closeAlert->setFixedSize(32, 32);
        closeAlert->setIconSize({18, 18});
        closeAlert->setCursor(Qt::PointingHandCursor);
        closeAlert->setFocusPolicy(Qt::StrongFocus);
        heading->addWidget(closeAlert);
        layout->addLayout(heading);
        layout->addWidget(entries);

        dismiss->setObjectName("accent");
        dismiss->setProperty("toolboxAction", true);
        dismiss->setDefault(true);
        layout->addWidget(dismiss, 0, Qt::AlignRight);
        connect(closeAlert, &QToolButton::clicked, this, &QDialog::reject);
        connect(dismiss, &QPushButton::clicked, this, &QDialog::accept);
        connect(this, &QDialog::finished, this, [this] { entries->clear(); });
        refreshTheme();
    }

    void present(const QList<Reminder> &due)
    {
        const bool visible = isVisible();
        if (!visible)
        {
            if (auto *monitor = QGuiApplication::screenAt(QCursor::pos()))
                setScreen(monitor);
        }
        const QRect work = screen()->availableGeometry().adjusted(12, 12, -12, -12);
        const int bottom = visible ? geometry().bottom() + 1 : work.bottom() + 1;
        for (const auto &reminder : due)
            entries->append(reminder);
        count->setText(QStringLiteral("%1 项").arg(entries->count()));
        count->setVisible(entries->count() > 1);
        entries->fitHeight(qBound(62, work.height() - 160, 196));
        const int width = qMin(424, work.width());
        resize(width, sizeHint().height());
        const int left = visible ? x() : work.right() + 1 - width;
        move(qBound(work.left(), left, qMax(work.left(), work.right() + 1 - width)),
             qBound(work.top(), bottom - height(), qMax(work.top(), work.bottom() + 1 - height())));
        if (!visible)
            dismiss->setFocus(Qt::OtherFocusReason);
        show();
        raise();
        setAccessibleDescription(QStringLiteral("%1 项提醒已到时间").arg(entries->count()));
        QAccessibleEvent announcement(this, QAccessible::Alert);
        QAccessible::updateAccessibility(&announcement);
    }

    void refreshTheme()
    {
        PanelStyle::styleDialog(*this);
        mark->setPixmap(PanelStyle::icon(PanelStyle::Glyph::Alarm, true).pixmap(mark->size(), mark->devicePixelRatioF()));
        closeAlert->setIcon(PanelStyle::icon(PanelStyle::Glyph::Close, false, PanelStyle::tokens().iconInk));
        update();
    }

  protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && heading->geometry().contains(event->position().toPoint()) &&
            windowHandle() && windowHandle()->startSystemMove())
            event->accept();
        else
            QDialog::mousePressEvent(event);
    }
};
} // namespace

struct AlarmPanel::State
{
    AlarmPanel &owner;
    QSettings &settings;
    QList<Reminder> pending;
    QTimer timer;
    QTabBar *mode = PanelStyle::sectionTabs();
    QLineEdit *title = new QLineEdit;
    QDateTimeEdit *scheduled = new QDateTimeEdit;
    std::array<QSpinBox *, 3> parts{};
    QLabel *icon = new QLabel;
    QLabel *feedback = label({}, "alarmError");
    QLabel *count = label({}, "alarmCount");
    QLabel *emptyIcon = new QLabel;
    QWidget *emptyQueue = new QWidget;
    QFrame *nextCard = new QFrame;
    ReminderTitle *nextTitle = new ReminderTitle("cardName");
    QLabel *nextTime = label({}, "alarmDigits");
    QLabel *nextDetail = label({}, "muted");
    AlarmDial *dial = new AlarmDial;
    QPushButton *addButton = action("添加提醒");
    QPushButton *cancelNext = cancelAction();
    ReminderList *queue = new ReminderList;
    QList<QPushButton *> cancelButtons;
    std::unique_ptr<AlarmAlert> alert;

    State(AlarmPanel &panel, QVBoxLayout &page, QSettings &storage) : owner(panel), settings(storage)
    {
        auto *surface = PanelStyle::surfaceCard();
        auto *layout = new QVBoxLayout(surface);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(PanelStyle::controlGap);
        page.addWidget(surface);
        auto *row = PanelStyle::adaptiveRow(*layout, 588, PanelStyle::pageInset);
        auto *composer = new QVBoxLayout;
        composer->setSpacing(PanelStyle::controlGap);
        row->addLayout(composer, 6);
        buildComposer(*composer);

        auto *queuePanel = new QFrame;
        queuePanel->setObjectName("alarmQueue");
        auto *queueLayout = new QVBoxLayout(queuePanel);
        queueLayout->setContentsMargins(12, 12, 12, 12);
        queueLayout->setSpacing(PanelStyle::controlGap);
        row->addWidget(queuePanel, 5);
        buildQueue(*queueLayout);
        for (const auto &value : settings.value(alarmKey).toList())
        {
            const auto entry = value.toMap();
            const QUuid id(entry.value("id").toString());
            const auto due = entry.value("due").toDateTime();
            const auto name = entry.value("title").toString();
            if (!id.isNull() && due.isValid() && !name.isEmpty() &&
                std::none_of(pending.cbegin(), pending.cend(), [id](const Reminder &item) { return item.id == id; }))
                pending.append({id, due, name, entry.value("countdown").toBool()});
        }
        QObject::connect(&timer, &QTimer::timeout, &owner, [this] { tick(); });
        timer.setInterval(250);
        refreshTheme();
        pendingChanged();
    }

    void buildComposer(QVBoxLayout &layout)
    {
        auto *heading = new QHBoxLayout;
        heading->setSpacing(PanelStyle::controlGap);
        icon->setFixedSize(24, 24);
        heading->addWidget(icon);
        heading->addWidget(label("闹钟", "cardName"), 1);
        layout.addLayout(heading);

        mode->setObjectName("alarmMode");
        mode->setAccessibleName("提醒方式");
        mode->setProperty("accentSelected", true);
        mode->setExpanding(true);
        mode->setUsesScrollButtons(false);
        mode->setIconSize({16, 16});
        mode->setCursor(Qt::PointingHandCursor);
        mode->addTab("倒计时");
        mode->addTab("指定时间");
        auto *modeTrack = new QFrame;
        modeTrack->setObjectName("alarmModeTrack");
        auto *modeLayout = new QHBoxLayout(modeTrack);
        modeLayout->setContentsMargins(4, 4, 4, 4);
        modeLayout->addWidget(mode);
        layout.addWidget(modeTrack);

        auto *countdownFields = new QWidget;
        auto *fields = new QGridLayout(countdownFields);
        fields->setContentsMargins(0, 0, 0, 0);
        fields->setVerticalSpacing(4);
        const std::array<const char *, 3> units{"小时", "分钟", "秒"};
        for (int i = 0; i < 3; ++i)
        {
            auto *part = new DurationPart;
            part->setRange(0, i == 0 ? 99 : 59);
            part->setAlignment(Qt::AlignCenter);
            part->setButtonSymbols(QAbstractSpinBox::UpDownArrows);
            part->setKeyboardTracking(false);
            part->setProperty("alarmPart", true);
            part->setAccessibleName(units[i]);
            part->setMinimumHeight(40);
            part->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            fields->addWidget(part, 0, i);
            fields->addWidget(label(units[i], "muted"), 1, i, Qt::AlignHCenter);
            fields->setColumnStretch(i, 1);
            parts[i] = part;
        }
        auto *presets = new QHBoxLayout;
        presets->setSpacing(PanelStyle::controlGap);
        for (int minutes : {5, 15, 30})
        {
            auto *preset = action(QStringLiteral("%1 分钟").arg(minutes));
            presets->addWidget(preset);
            QObject::connect(preset, &QPushButton::clicked, &owner, [this, minutes] { setDuration(minutes); });
        }
        presets->addStretch();
        fields->addLayout(presets, 2, 0, 1, 3);
        setDuration(5);

        auto *dateFields = new QWidget;
        auto *dateLayout = new QVBoxLayout(dateFields);
        dateLayout->setContentsMargins(0, 0, 0, 0);
        dateLayout->setSpacing(6);
        dateLayout->addWidget(label("提醒日期和时间", "muted"));
        scheduled->setAccessibleName("提醒日期和时间（精确到秒）");
        scheduled->setDisplayFormat("yyyy-MM-dd  HH:mm:ss");
        scheduled->setMinimumDate(QDate::currentDate());
        scheduled->setDateTime(defaultTime());
        scheduled->setKeyboardTracking(false);
        PanelStyle::styleTimeEditor(scheduled);
        dateLayout->addWidget(scheduled);
        dateLayout->addStretch();
        auto *editor = new QStackedWidget;
        editor->addWidget(countdownFields);
        editor->addWidget(dateFields);
        layout.addWidget(editor);

        title->setPlaceholderText("例如：休息一下");
        title->setAccessibleName("提醒名称，可选");
        title->setMaxLength(48);
        title->setMinimumHeight(36);
        layout.addWidget(label("提醒名称（可选）", "muted"));
        layout.addWidget(title);

        feedback->hide();
        layout.addWidget(feedback);
        auto *footer = new QHBoxLayout;
        addButton->setObjectName("accent");
        addButton->setProperty("toolboxAction", true);
        footer->addWidget(addButton);
        footer->addSpacing(4);
        footer->addWidget(label("收起到托盘后仍会提醒", "muted"), 1);
        layout.addLayout(footer);
        layout.addStretch();

        QObject::connect(mode, &QTabBar::currentChanged, &owner, [this, editor](int index) {
            editor->setCurrentIndex(index);
            refreshModeIcons();
            if (index == 1 && scheduled->dateTime() <= QDateTime::currentDateTime())
                scheduled->setDateTime(defaultTime());
            feedback->hide();
        });
        QObject::connect(addButton, &QPushButton::clicked, &owner, [this] { addReminder(); });
        QObject::connect(title, &QLineEdit::returnPressed, &owner, [this] { addReminder(); });
    }

    void buildQueue(QVBoxLayout &layout)
    {
        auto *heading = new QHBoxLayout;
        heading->addWidget(label("待提醒", "workspaceField"), 1);
        heading->addWidget(count);
        layout.addLayout(heading);

        auto *empty = new QVBoxLayout(emptyQueue);
        empty->setContentsMargins(0, 8, 0, 8);
        empty->setSpacing(PanelStyle::controlGap);
        empty->addStretch();
        emptyIcon->setFixedSize(28, 28);
        empty->addWidget(emptyIcon, 0, Qt::AlignHCenter);
        empty->addWidget(label("暂无待提醒", "muted"), 0, Qt::AlignHCenter);
        empty->addStretch();
        layout.addWidget(emptyQueue, 1);

        nextCard->setObjectName("alarmNext");
        auto *feature = new QVBoxLayout(nextCard);
        feature->setContentsMargins(0, 4, 0, 4);
        feature->setSpacing(PanelStyle::textGap);
        auto *top = new QHBoxLayout;
        top->addWidget(label("下一项", "alarmKicker"), 1);
        top->addWidget(cancelNext);
        feature->addLayout(top);
        auto *summary = new QHBoxLayout;
        summary->setSpacing(12);
        auto *information = new QVBoxLayout;
        information->setSpacing(2);
        nextTime->setWordWrap(false);
        information->addWidget(nextTime);
        information->addWidget(nextTitle);
        information->addWidget(nextDetail);
        summary->addLayout(information, 1);
        summary->addWidget(dial, 0, Qt::AlignVCenter);
        feature->addLayout(summary);
        layout.addWidget(nextCard);
        layout.addWidget(queue);
        layout.addStretch();
        QObject::connect(cancelNext, &QPushButton::clicked, &owner, [this] {
            if (!pending.isEmpty())
                remove(pending.front().id);
        });
    }

    static QPushButton *cancelAction()
    {
        auto *button = action("取消");
        button->setObjectName("alarmCancel");
        return button;
    }

    static QDateTime defaultTime()
    {
        const auto now = QDateTime::currentDateTime();
        return now.addMSecs((300 - now.time().second()) * 1000 - now.time().msec());
    }

    void setDuration(int minutes)
    {
        parts[0]->setValue(0);
        parts[1]->setValue(minutes);
        parts[2]->setValue(0);
        feedback->hide();
    }

    void showError(const QString &message, QWidget *field = nullptr)
    {
        feedback->setText(message);
        feedback->show();
        if (field)
            field->setFocus(Qt::OtherFocusReason);
        QAccessibleEvent announcement(feedback, QAccessible::Alert);
        QAccessible::updateAccessibility(&announcement);
    }

    void addReminder()
    {
        const bool countdown = mode->currentIndex() == 0;
        const auto now = QDateTime::currentDateTimeUtc();
        QDateTime due;
        if (countdown)
        {
            for (auto *part : parts)
                part->interpretText();
            const int seconds = parts[0]->value() * 3600 + parts[1]->value() * 60 + parts[2]->value();
            if (seconds == 0)
                return showError("请输入大于零的倒计时。", parts[1]);
            due = now.addSecs(seconds);
        }
        else
        {
            scheduled->interpretText();
            due = scheduled->dateTime().toUTC();
            if (!due.isValid() || due <= now)
                return showError("请选择晚于现在的日期和时间。", scheduled);
        }
        const QString name = title->text().trimmed();
        pending.append({QUuid::createUuid(), due,
                        name.isEmpty() ? (countdown ? "倒计时提醒" : "定时提醒") : name, countdown});
        if (!save())
        {
            pending.removeLast();
            settings.setValue(alarmKey, serialized());
            return showError("提醒保存失败，请检查简助手的设置存储权限。");
        }
        title->clear();
        feedback->hide();
        pendingChanged();
        QAccessibleEvent announcement(count, QAccessible::Alert);
        QAccessible::updateAccessibility(&announcement);
    }

    void remove(QUuid id)
    {
        const auto item = std::find_if(pending.begin(), pending.end(), [id](const Reminder &entry) { return entry.id == id; });
        if (item == pending.end())
            return;
        const Reminder removed = *item;
        pending.erase(item);
        if (!save())
        {
            pending.append(removed);
            settings.setValue(alarmKey, serialized());
            pendingChanged();
            return showError("取消失败，请检查简助手的设置存储权限。");
        }
        feedback->hide();
        pendingChanged();
    }

    QVariantList serialized() const
    {
        QVariantList entries;
        for (const auto &item : pending)
            entries.append(QVariantMap{{"id", item.id.toString()}, {"due", item.due},
                                       {"title", item.title}, {"countdown", item.countdown}});
        return entries;
    }

    bool save()
    {
        settings.setValue(alarmKey, serialized());
        settings.sync();
        return settings.status() == QSettings::NoError;
    }

    void pendingChanged()
    {
        auto *focused = qobject_cast<QPushButton *>(QApplication::focusWidget());
        const auto oldIndex = cancelButtons.indexOf(focused);
        const auto focusedId = oldIndex >= 0 ? focused->property("reminderId").toUuid() : QUuid{};
        std::stable_sort(pending.begin(), pending.end(), [](const Reminder &a, const Reminder &b) { return a.due < b.due; });
        count->setText(QStringLiteral("%1 项").arg(pending.size()));
        count->setAccessibleName(QStringLiteral("%1 项待提醒").arg(pending.size()));
        const bool hasNext = !pending.empty();
        count->setVisible(hasNext);
        nextCard->setVisible(hasNext);
        emptyQueue->setVisible(!hasNext);
        queue->clear();
        cancelButtons.clear();
        if (hasNext)
        {
            const auto &next = pending.front();
            nextTitle->setName(next.title);
            cancelNext->setAccessibleName("取消提醒 " + next.title);
            cancelNext->setProperty("reminderId", next.id);
            cancelButtons.append(cancelNext);
            dial->setTime(next.due.toLocalTime().time());
            refreshNext(QDateTime::currentDateTimeUtc());
            if (!timer.isActive())
                timer.start();
        }
        else
            timer.stop();
        for (qsizetype i = 1; i < pending.size(); ++i)
        {
            const auto &item = pending[i];
            auto *cancel = cancelAction();
            cancel->setAccessibleName("取消提醒 " + item.title);
            cancel->setProperty("reminderId", item.id);
            QObject::connect(cancel, &QPushButton::clicked, &owner, [this, id = item.id] { remove(id); });
            queue->append(item, cancel);
            cancelButtons.append(cancel);
        }
        queue->fitHeight(108);
        if (oldIndex >= 0)
        {
            const auto same = std::find_if(cancelButtons.cbegin(), cancelButtons.cend(), [focusedId](QPushButton *button) {
                return button->property("reminderId").toUuid() == focusedId;
            });
            auto *target = addButton;
            if (hasNext)
                target = same != cancelButtons.cend() ? *same : cancelButtons[qMin(oldIndex, cancelButtons.size() - 1)];
            target->setFocus(Qt::TabFocusReason);
        }
    }

    void refreshNext(const QDateTime &now)
    {
        const auto &next = pending.front();
        const auto text = next.countdown
            ? remainingTime(qMax<qint64>(0, (now.msecsTo(next.due) + 999) / 1000))
            : next.due.toLocalTime().toString("HH:mm:ss");
        if (nextTime->text() != text)
            nextTime->setText(text);
        const auto detail = reminderMode(next) + " · " +
                            (next.countdown ? localTime(next.due) : localDay(next.due.toLocalTime().date()));
        if (nextDetail->text() != detail)
            nextDetail->setText(detail);
    }

    void tick()
    {
        const auto now = QDateTime::currentDateTimeUtc();
        const auto firstFuture = std::upper_bound(pending.cbegin(), pending.cend(), now,
                                                [](const QDateTime &time, const Reminder &item) { return time < item.due; });
        const auto dueCount = firstFuture - pending.cbegin();
        if (dueCount == 0)
        {
            refreshNext(now);
            return;
        }
        const QList<Reminder> due(pending.cbegin(), firstFuture);
        pending.remove(0, dueCount);
        if (!save())
            showError("提醒状态保存失败，重启后可能会再次提示。");
        pendingChanged();
        if (!alert)
            alert = std::make_unique<AlarmAlert>();
        alert->present(due);
        if (!MessageBeep(MB_ICONASTERISK))
            QApplication::beep();
    }

    void refreshModeIcons()
    {
        const auto &theme = PanelStyle::tokens();
        const auto ink = [this, &theme](int tab) { return tab == mode->currentIndex() ? theme.accentInk : theme.iconInk; };
        mode->setTabIcon(0, PanelStyle::icon(PanelStyle::Glyph::Timer, false, ink(0)));
        mode->setTabIcon(1, PanelStyle::icon(PanelStyle::Glyph::Calendar, false, ink(1)));
    }

    void refreshTheme()
    {
        refreshModeIcons();
        icon->setPixmap(PanelStyle::icon(PanelStyle::Glyph::Alarm, false, PanelStyle::tokens().link)
                            .pixmap(icon->size(), icon->devicePixelRatioF()));
        emptyIcon->setPixmap(PanelStyle::icon(PanelStyle::Glyph::Alarm, false, PanelStyle::tokens().placeholder)
                                 .pixmap(emptyIcon->size(), emptyIcon->devicePixelRatioF()));
        dial->update();
        if (alert)
            alert->refreshTheme();
    }
};

AlarmPanel::AlarmPanel(QVBoxLayout &page, QSettings &settings, QObject *parent)
    : QObject(parent), state(std::make_unique<State>(*this, page, settings))
{
}

AlarmPanel::~AlarmPanel() = default;

void AlarmPanel::refreshTheme()
{
    state->refreshTheme();
}
