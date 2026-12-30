#include "skyline.h"
#include "ui/actionscene.h"
#include "ui/panelstyle.h"

namespace
{
using Action = Skyline::Action;
using Options = Skyline::Options;
using Edge = Skyline::Edge;
using Effect = Skyline::Effect;

class ToolChoice final : public QAbstractButton
{
    QImage image;
    bool panel;

  public:
    explicit ToolChoice(Action a) : image(Skyline::artwork(a)), panel(a == Action::Panel)
    {
        setText(Skyline::label(a));
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(58);
    }
    void paintEvent(QPaintEvent *) override
    {
        const auto &t = PanelStyle::tokens();
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const auto outline = hasFocus()    ? t.highlight
                             : isChecked() ? QColor::fromRgbF(t.link.redF(), t.link.greenF(), t.link.blueF(), .46)
                                           : t.divider;
        p.setPen(QPen(outline, hasFocus() ? 2. : 1.));
        auto fill = t.highlight;
        fill.setAlpha(isChecked() ? (underMouse() ? 46 : 28) : underMouse() ? 16 : 0);
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 10, 10);
        const int mid = height() / 2;
        const int margin = width() >= 146 ? 13 : 7;
        QRect art(margin, mid - 12, 24, 24);
        if (panel)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(t.highlight);
            p.drawRoundedRect(art, 6, 6);
            art.adjust(3, 3, -3, -3);
        }
        p.drawImage(art, image);
        p.setPen(t.text);
        QRect textBox(margin + 31, 0, width() - 2 * margin - 50, height());
        auto f = font();
        f.setWeight(isChecked() ? QFont::DemiBold : QFont::Normal);
        if (QFontMetrics(f).horizontalAdvance(text()) > textBox.width())
            f.setPixelSize(qMax(11, textBox.width() / 4));
        p.setFont(f);
        p.drawText(textBox, Qt::AlignVCenter | Qt::AlignLeft, text());
        QRect box(width() - margin - 16, mid - 8, 16, 16);
        p.setBrush(isChecked() ? QBrush(t.highlight) : Qt::NoBrush);
        p.setPen(QPen(isChecked() ? t.highlight : t.placeholder, 1));
        p.drawRoundedRect(box, 4, 4);
        if (isChecked())
        {
            p.setPen(QPen(t.highlightedText, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.translate(box.topLeft());
            p.drawPolyline(QPolygonF{{3, 8}, {7, 12}, {13, 5}});
        }
    }
};

class Trial final : public QDialog
{
    Options opt;
    Skyline *bar;
    QCheckBox *sim;
    QLabel *message;
    void hint()
    {
        const QString edge = opt.edge == Edge::Top ? "顶部" : opt.edge == Edge::Left ? "左侧" : "右侧";
        message->setText(opt.quiet && sim->isChecked()
                             ? "已模拟应用全屏，边缘触发暂停。关闭模拟后可继续试用。"
                             : QString("将鼠标移到屏幕%1高亮边缘，停留 %2 ms 展开。移开 %3 ms 后收起。")
                                   .arg(edge)
                                   .arg(opt.wait)
                                   .arg(opt.hideDelay));
        update();
    }

  public:
    Trial(QWidget *parent, const Options &value) : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint), opt(value)
    {
        setWindowTitle("试用边缘触发");
        setStyleSheet(PanelStyle::stylesheet());
        auto *l = new QVBoxLayout(this);
        auto *card = PanelStyle::workspaceSurface(*l);
        card->parentWidget()->setFixedWidth(398);
        l->setAlignment(card->parentWidget(), Qt::AlignCenter);
        auto *header = new QLabel("试用边缘触发");
        header->setObjectName("section");
        card->addWidget(header);
        message = new QLabel;
        message->setWordWrap(true);
        message->setMinimumHeight(50);
        card->addWidget(message);
        auto *row = new QHBoxLayout;
        card->addLayout(row);
        sim = PanelStyle::toggle("模拟应用全屏");
        row->addWidget(sim);
        row->addWidget(new QLabel("模拟应用全屏"));
        row->addStretch();
        auto *back = new QPushButton("退出试用   Esc");
        back->setObjectName("accent");
        row->addWidget(back);
        connect(back, &QPushButton::clicked, this, &QDialog::reject);
        bar = new Skyline(Skyline::Mode::Trial, this);
        bar->configure(opt);
        bar->blocked = [this] { return !isActiveWindow() || (sim->isChecked() && opt.quiet); };
        bar->triggered = [this](Action a) {
            message->setText("已选「" + Skyline::label(a) + "」。试用期间不会启动工具。");
        };
        connect(sim, &QCheckBox::toggled, this, [this] {
            bar->dismiss();
            hint();
        });
        hint();
        setScreen(parent->screen());
        setGeometry(parent->screen()->geometry());
        setWindowState(Qt::WindowFullScreen);
        bar->setRunning(true);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const auto &image = PanelStyle::landscape(PanelStyle::darkTheme());
        QSize fit = image.size().scaled(size(), Qt::KeepAspectRatioByExpanding);
        p.drawPixmap(QRect((width() - fit.width()) / 2, (height() - fit.height()) / 2, fit.width(), fit.height()),
                     image);
        p.fillRect(rect(), QColor(4, 26, 52, 60));
        if (sim->isChecked() && opt.quiet)
            return;
        QRect edge = rect();
        if (opt.edge == Edge::Top)
            edge.setHeight(6);
        else if (opt.edge == Edge::Left)
            edge.setWidth(6);
        else
            edge.setLeft(width() - 6);
        p.fillRect(edge, QColor("#91fbff"));
    }
};

class SkylinePage final : public QObject
{
    Skyline &desktop;
    Options opt;
    Skyline *preview;
    QWidget *body, *title;
    QCheckBox *enabled, *zoom;
    QLabel *state, *summary, *position;
    QTabBar *edges, *sections;
    QPushButton *play, *test, *reset;
    QComboBox *effects;
    QBoxLayout *deck, *toolbar, *styleColumns;
    QGridLayout *grid;
    QList<ToolChoice *> tools;
    QList<QWidget *> panes, timings;
    QWidget *textSizeRow = nullptr, *topDistanceRow = nullptr;
    QList<std::function<void()>> readers;
    int columns = 0;
    bool syncing = false;
    void arrange()
    {
        const int width = body->width() - 2 * PanelStyle::workspaceInset;
        const bool side = opt.edge != Edge::Top;
        const bool beside = side && width >= 570;
        const int previewWidth = qBound(145, width / 4, 225);
        const int inside = width - (beside ? previewWidth + 14 : 0) - 36;
        const int cols = qBound(1, (inside + 10) / 151, 5);
        const bool narrow = width < 555;
        toolbar->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        position->setVisible(width > 680);
        state->setVisible(width > 520);
        deck->setDirection(!beside                   ? QBoxLayout::TopToBottom
                           : opt.edge == Edge::Right ? QBoxLayout::RightToLeft
                                                     : QBoxLayout::LeftToRight);
        preview->setMinimumSize(beside ? previewWidth : 0, side ? 494 : 168);
        preview->setMaximumSize(beside ? previewWidth : QWIDGETSIZE_MAX, beside ? QWIDGETSIZE_MAX : side ? 494 : 168);
        styleColumns->setSpacing(inside < 560 ? 6 : 26);
        styleColumns->setDirection(inside < 560 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        if (columns == cols)
            return;
        columns = cols;
        for (int i = 0; i < tools.size(); ++i)
        {
            grid->removeWidget(tools[i]);
            grid->addWidget(tools[i], i / columns, i % columns);
        }
    }
    bool eventFilter(QObject *obj, QEvent *e) override
    {
        if (obj == body)
        {
            if (e->type() == QEvent::Show || e->type() == QEvent::Hide)
                title->setVisible(e->type() == QEvent::Show);
            if (e->type() == QEvent::Resize || e->type() == QEvent::Show)
                arrange();
        }
        return false;
    }
    void sync()
    {
        QScopedValueRollback guard(syncing, true);
        enabled->setChecked(opt.enabled);
        state->setText(opt.enabled ? "已启用" : "已关闭");
        edges->setCurrentIndex(int(opt.edge));
        test->setEnabled(opt.enabled);
        effects->setCurrentIndex(int(opt.effect));
        for (auto &read : readers)
            read();
        const bool motion = opt.effect != Effect::None && PanelStyle::motionEnabled();
        zoom->setEnabled(motion);
        play->setEnabled(motion);
        for (auto *row : timings)
            row->setEnabled(motion);
        textSizeRow->setEnabled(opt.labels);
        topDistanceRow->setEnabled(opt.edge == Edge::Top);
        for (int i = 0; i < tools.size(); ++i)
        {
            const bool active = opt.order.contains(Action(i));
            tools[i]->setChecked(active);
            tools[i]->setEnabled(!active || opt.order.size() > 1);
        }
        summary->setText(QString("已选 %1 / %2    %3")
                             .arg(opt.order.size())
                             .arg(tools.size())
                             .arg(opt.order.size() == 1   ? "至少保留一个挂件"
                                  : opt.edge == Edge::Top ? "点击工具添加或移除"
                                                          : "拖动挂件排序"));
        arrange();
        preview->configure(opt);
    }
    void apply(bool replay = false)
    {
        if (syncing)
            return;
        desktop.configure(opt);
        sync();
        if (replay)
            preview->replay();
    }
    QVBoxLayout *pane()
    {
        auto *w = new QWidget;
        auto *l = new QVBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(10);
        panes.append(w);
        return l;
    }
    QHBoxLayout *row(QVBoxLayout *parent, QString label, QString hint = {})
    {
        auto *w = new QWidget;
        auto *l = new QHBoxLayout(w);
        parent->addWidget(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(10);
        auto *text = new QVBoxLayout;
        text->setAlignment(Qt::AlignVCenter);
        text->setSpacing(3);
        l->addLayout(text);
        text->addWidget(new QLabel(label));
        if (!hint.isEmpty())
        {
            auto *note = new QLabel(hint);
            note->setObjectName("muted");
            note->setWordWrap(true);
            text->addWidget(note);
        }
        w->setMinimumHeight(hint.isEmpty() ? 45 : 68);
        return l;
    }
    QCheckBox *toggle(QVBoxLayout *parent, QString name, bool Options::*member, QString hint = {})
    {
        auto *l = row(parent, name, hint);
        l->setStretch(0, 1);
        auto *box = PanelStyle::toggle(name);
        l->addWidget(box);
        readers.append([this, box, member] { box->setChecked(opt.*member); });
        connect(box, &QCheckBox::toggled, this, [this, member](bool on) {
            if (!syncing)
            {
                opt.*member = on;
                apply();
            }
        });
        return box;
    }
    QWidget *range(QVBoxLayout *parent, QString name, int Options::*member, int low, int high, QString hint = {})
    {
        auto *l = row(parent, name, hint);
        const bool time = member == &Options::wait || member == &Options::hideDelay || member == &Options::enter ||
                          member == &Options::exit;
        const int step = time ? 10 : 1;
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setRange(low / step, high / step);
        slider->setAccessibleName(name);
        slider->setMinimumWidth(48);
        slider->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto *field = new QSpinBox;
        field->setButtonSymbols(QAbstractSpinBox::NoButtons);
        field->setAlignment(Qt::AlignCenter);
        field->setRange(low, high);
        field->setSingleStep(step);
        field->setSuffix(time ? " ms" : " px");
        if (member == &Options::cardScale)
        {
            field->setSuffix(" %");
            field->setToolTip("整体缩放卡片、图标和文字。空间不足时会自动适配。");
            field->setProperty("deskAllowTooltip", true);
        }
        if (member == &Options::topDistance)
        {
            field->setSpecialValueText("自动");
            const QString help = "绳子最低点到屏幕顶部的距离。仅顶部位置可设置，0 为水平。";
            for (auto *widget : {static_cast<QWidget *>(field), static_cast<QWidget *>(slider), l->parentWidget()})
            {
                widget->setToolTip(help);
                widget->setAccessibleDescription(help);
                widget->setProperty("deskAllowTooltip", true);
            }
        }
        field->setKeyboardTracking(false);
        field->setAccessibleName(name);
        field->setFixedWidth(time ? 86 : 72);
        l->setStretch(0, hint.isEmpty() ? 0 : 5);
        l->addWidget(slider, 4);
        l->addWidget(field);
        const bool duration = member == &Options::enter || member == &Options::exit;
        if (duration)
            timings.append(l->parentWidget());
        readers.append([this, member, slider, field, step] {
            field->setValue(opt.*member);
            slider->setValue(opt.*member / step);
        });
        connect(slider, &QSlider::valueChanged, this, [field, step](int n) { field->setValue(n * step); });
        connect(field, &QSpinBox::valueChanged, this, [this, member, step](int n) {
            if (syncing)
                return;
            opt.*member = qRound(double(n) / step) * step;
            apply();
        });
        if (duration)
        {
            connect(slider, &QSlider::sliderReleased, preview, &Skyline::replay);
            connect(field, &QSpinBox::editingFinished, preview, &Skyline::replay);
        }
        return l->parentWidget();
    }

  public:
    SkylinePage(QVBoxLayout &layout, Skyline &bar, QHBoxLayout &titleRow)
        : QObject(layout.parentWidget()), desktop(bar), opt(bar.options()), body(layout.parentWidget())
    {
        title = new QWidget;
        auto *head = new QHBoxLayout(title);
        head->setContentsMargins(10, 0, 0, 0);
        enabled = PanelStyle::toggle("启用晾衣绳");
        state = new QLabel;
        head->addWidget(enabled);
        head->addWidget(state);
        titleRow.insertWidget(2, title);
        title->hide();
        connect(enabled, &QCheckBox::toggled, this, [this](bool on) {
            if (!syncing)
            {
                opt.enabled = on;
                apply();
            }
        });

        layout.setSpacing(12);
        auto *barLayout = PanelStyle::workspaceSurface(layout);
        barLayout->setContentsMargins(14, 10, 14, 10);
        toolbar = new QBoxLayout(QBoxLayout::LeftToRight);
        barLayout->addLayout(toolbar);
        auto *locations = new QHBoxLayout;
        toolbar->addLayout(locations);
        position = new QLabel("显示位置");
        locations->addWidget(position);
        edges = PanelStyle::sectionTabs();
        edges->setAccessibleName("显示位置");
        for (auto name : {"顶部", "左侧", "右侧"})
            edges->addTab(name);
        locations->addWidget(edges);
        locations->addStretch();
        auto *buttons = new QHBoxLayout;
        buttons->setSpacing(8);
        toolbar->addLayout(buttons);
        reset = new QPushButton("恢复默认");
        play = new QPushButton("重播动画");
        test = new QPushButton("试用触发");
        test->setObjectName("accent");
        for (auto *button : {reset, play, test})
            buttons->addWidget(button);
        deck = new QBoxLayout(QBoxLayout::TopToBottom);
        deck->setSpacing(14);
        layout.addLayout(deck);
        preview = new Skyline(Skyline::Mode::Editor, body);
        deck->addWidget(preview);
        auto *settings = PanelStyle::workspaceSurface(*deck, 1);

        settings->setContentsMargins(18, 15, 18, 17);
        sections = PanelStyle::sectionTabs();
        sections->setAccessibleName("晾衣绳设置分区");
        for (auto name : {"显示内容", "触发与隐藏", "外观与动画"})
            sections->addTab(name);
        settings->addWidget(sections);
        settings->addWidget(PanelStyle::sectionDivider());
        auto *contents = pane();
        auto *strip = new QHBoxLayout;
        contents->addLayout(strip);
        summary = new QLabel;
        summary->setWordWrap(true);
        strip->addWidget(summary, 1);
        auto *restore = new QPushButton("恢复默认排列");
        strip->addWidget(restore);
        grid = new QGridLayout;
        grid->setSpacing(10);
        contents->addLayout(grid);
        for (int i = 0; i < int(Action::Count); ++i)
        {
            auto *tool = new ToolChoice(Action(i));
            tools.append(tool);
            connect(tool, &QAbstractButton::clicked, this, [this, i](bool checked) {
                if (checked)
                    opt.order.append(Action(i));
                else if (opt.order.size() > 1)
                    opt.order.removeAll(Action(i));
                apply();
            });
        }
        auto *trigger = pane();
        range(trigger, "触发延迟", &Options::wait, 0, 1500, "在边缘停留后展开，设为 0 可立即触发。");
        trigger->addWidget(PanelStyle::sectionDivider());
        range(trigger, "隐藏延迟", &Options::hideDelay, 0, 3000, "移出后开始计时，返回时取消收起。");
        trigger->addWidget(PanelStyle::sectionDivider());
        toggle(trigger, "全屏时暂停边缘触发", &Options::quiet, "只暂停全屏应用所在的屏幕，退出全屏后自动恢复。");
        auto *style = pane();
        styleColumns = new QBoxLayout(QBoxLayout::LeftToRight);
        styleColumns->setSpacing(22);
        style->addLayout(styleColumns);
        auto *left = new QVBoxLayout;
        auto *right = new QVBoxLayout;
        left->setSpacing(6);
        right->setSpacing(6);
        styleColumns->addLayout(left, 1);
        styleColumns->addLayout(right, 1);
        range(left, "卡片整体大小", &Options::cardScale, Options::minCardScale, Options::maxCardScale);
        range(left, "图标大小", &Options::size, Options::minSize, Options::maxSize);
        range(left, "挂件圆角", &Options::radius, 0, 32);
        range(left, "图标间距", &Options::gap, Options::minGap, Options::maxGap);
        textSizeRow = range(left, "文字大小", &Options::textSize, Options::minTextSize, Options::maxTextSize);
        toggle(left, "显示名称", &Options::labels);
        topDistanceRow = range(right, "距顶部最大距离", &Options::topDistance, Options::automaticTopDistance,
                               Options::maxTopDistance);
        effects = PanelStyle::choiceBox();
        effects->setAccessibleName("动画效果");
        effects->setMinimumWidth(152);
        effects->addItems({"滑入并轻摆", "滑入", "淡入淡出", "无动画"});
        auto *motion = row(right, "动画效果");
        motion->addStretch();
        motion->addWidget(effects);
        range(right, "展开时长", &Options::enter, 50, 800);
        range(right, "收起时长", &Options::exit, 50, 800);
        zoom = toggle(right, "悬停放大", &Options::zoom);
        for (auto *w : panes)
        {
            settings->addWidget(w);
            w->setVisible(w == panes.first());
        }
        settings->addStretch();
        layout.addStretch();

        connect(sections, &QTabBar::currentChanged, this, [this](int n) {
            for (int i = 0; i < panes.size(); ++i)
                panes[i]->setVisible(i == n);
        });
        connect(edges, &QTabBar::currentChanged, this, [this](int n) {
            if (!syncing)
            {
                opt.edge = Edge(n);
                apply(true);
            }
        });
        connect(effects, &QComboBox::currentIndexChanged, this, [this](int n) {
            if (!syncing)
            {
                opt.effect = Effect(n);
                apply(true);
            }
        });
        connect(play, &QPushButton::clicked, preview, &Skyline::replay);
        connect(test, &QPushButton::clicked, this, [this] {
            desktop.dismiss();
            Trial trial(body, opt);
            trial.exec();
        });
        connect(restore, &QPushButton::clicked, this, [this] {
            opt.order = Options{}.order;
            apply(true);
        });
        connect(reset, &QPushButton::clicked, this, [this] {
            if (PanelStyle::confirm(body, "恢复晾衣绳默认设置", "将重置显示内容、位置、延迟和外观，保留当前启用状态。",
                                    "恢复默认"))
            {
                const bool on = opt.enabled;
                opt = Options{};
                opt.enabled = on;
                apply(true);
            }
        });
        desktop.reordered = [this](const Skyline::Order &order) {
            opt.order = order;
            sync();
        };
        preview->reordered = [this](const Skyline::Order &order) {
            opt.order = order;
            apply();
        };
        body->installEventFilter(this);
        sync();
    }
};
} // namespace
void addSkylinePage(QVBoxLayout &layout, Skyline &desktop, QHBoxLayout &titleRow)
{
    new SkylinePage(layout, desktop, titleRow);
}
