#include "quickpanel.h"
#include "ui/glass.h"
#include "ui/actionscene.h"
#include "system/systemsampler.h"

namespace
{
using PanelStyle::Glyph;

QIcon quickToolIcon(Glyph glyph)
{
    // Strong silhouettes in a consistent set of enamel tiles, legible on both glass surfaces.
    QColor start, end;
    switch (glyph)
    {
    case Glyph::Pin: start = "#62b3ff"; end = "#2754e2"; break;
    case Glyph::Pipette: start = "#41e3ca"; end = "#007b95"; break;
    case Glyph::Alarm: start = "#ffa176"; end = "#ed4749"; break;
    case Glyph::Memo: start = "#ffcb56"; end = "#ec8411"; break;
    case Glyph::Eye: start = "#61dfad"; end = "#079175"; break;
    case Glyph::Activity: start = "#69bcfc"; end = "#2461bf"; break;
    default: start = "#a1b6c8"; end = "#485c77"; break;
    }
    QPixmap tile(112, 112);
    tile.fill(Qt::transparent);
    QPainter p(&tile);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient enamel(16, 2, 91, 106);
    enamel.setColorAt(0, start);
    enamel.setColorAt(1, end);
    p.setPen(Qt::NoPen);
    p.setBrush(enamel);
    p.drawRoundedRect(QRectF(3, 3, 106, 106), 31, 31);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 66), 2));
    p.drawRoundedRect(QRectF(6, 6, 100, 100), 28, 28);
    PanelStyle::icon(glyph, false, Qt::white).paint(&p, QRect(16, 16, 80, 80));
    p.end();
    return QIcon(tile);
}

class LaunchButton final : public QPushButton
{
    Glyph glyph;
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto &t = PanelStyle::tokens();
        constexpr int radius = 21;
        const auto bounds = QRectF(rect()).adjusted(.6, .6, -.6, -.6);
        QPainterPath clip;
        clip.addRoundedRect(bounds, radius, radius);
        p.setClipPath(clip);
        PanelStyle::paintGlassScene(p, rect(), glyph, true);
        const bool hot = isEnabled() && (underMouse() || hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange));
        if (isDown())
            p.fillRect(rect(), QColor(15, 39, 74, 28));
        const int left = width() < 350 ? 18 : 25;
        const int y = qMax(28, (height() - 59) / 2 - 33);
        QFont f = font();
        f.setPixelSize(width() < 350 ? 21 : 25);
        f.setBold(true);
        p.setFont(f);
        p.setPen(t.text);
        p.drawText(QRect(left, y, width() - left, 36), Qt::AlignVCenter, accessibleName());
        const auto shortcut = property("shortcutLabel").toString();
        const QRect keys(left, y + 45, width() / 2 - left, 23);
        if (!shortcut.isEmpty())
            PanelStyle::paintShortcut(p, keys, shortcut);
        else
        {
            f.setPixelSize(13);
            f.setBold(false);
            p.setFont(f);
            p.setPen(t.placeholder);
            p.drawText(keys, Qt::AlignVCenter, glyph == Glyph::Video ? "框选录制范围" : "框选或标注");
        }
        PanelStyle::paintLaunchArrow(p, {width() - 38., height() - 36.}, hot);
        if (!isEnabled())
            p.fillRect(rect(), QColor(63, 80, 101, 97));
        p.setClipping(false);
        p.setPen(QPen(hot ? t.link : t.surfaceBorder, hot ? 2 : 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(bounds, radius, radius);
    }

  public:
    LaunchButton(Glyph g, const QString &name) : glyph(g)
    {
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
        setProperty("deskHoverDelegated", true);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    }
};
} // namespace

QuickPanel::QuickPanel(QWidget *owner, PanelStyle::TitleBar *bar)
    : QWidget(owner), title(bar), mode(new QPushButton), metrics(new QPushButton), folder(new QPushButton)
{
    auto *shell = new QVBoxLayout(this);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);
    shell->addWidget(title);
    shell->addWidget(full, 1);
    shell->addWidget(quick, 1);
    expanded = owner->size();
    auto *pages = new QHBoxLayout(full);
    pages->setContentsMargins(0, 0, 0, 0);
    pages->setSpacing(0);
    mode->setObjectName("quickSwitch");
    mode->setCursor(Qt::PointingHandCursor);
    title->actions->insertWidget(0, mode);
    title->actions->setSpacing(5);
    connect(mode, &QPushButton::clicked, this, [this] { switchMode(!active); });

    auto *column = new QVBoxLayout(quick);
    column->setContentsMargins(21, 0, 21, 0);
    column->setSpacing(0);
    auto *launch = new QHBoxLayout;
    launch->setSpacing(14);
    column->addLayout(launch, 1);
    for (auto id : {Area, Record})
    {
        auto *b =
            new LaunchButton(id == Record ? Glyph::Video : Glyph::Screenshot, id == Record ? "区域录制" : "区域截图");
        actions[id] = b;
        launch->addWidget(b, 1);
    }
    auto add = [this](Action id, const QString &name) {
        auto *b = new QPushButton(name, quick);
        b->setAccessibleName(name);
        b->setObjectName("quickOption");
        b->setFixedHeight(32);
        b->setCursor(Qt::PointingHandCursor);
        actions[id] = b;
    };
    add(Entire, "全屏截图");
    add(Long, "长截图");
    add(Timed, "定时截图");
    add(FullRecord, "全屏录制");
    add(RecordSettings, "录制设置");
    // Options form separate hit targets over the two launch surfaces.
    auto *shelf = PanelStyle::surfaceCard();
    shelf->setFixedHeight(108);
    column->addSpacing(14);
    dock = new QHBoxLayout(shelf);
    dock->setContentsMargins(PanelStyle::cardInset, PanelStyle::textGap, PanelStyle::cardInset, 0);
    dock->setSpacing(PanelStyle::textGap);
    column->addWidget(shelf);
    auto *bottom = new QWidget;
    bottom->setFixedHeight(56);
    auto *row = new QHBoxLayout(bottom);
    row->setContentsMargins(0, 6, 78, 6);
    for (auto *b : {folder, metrics})
    {
        b->setObjectName("quickFooter");
        b->setCursor(Qt::PointingHandCursor);
        row->addWidget(b);
        if (b == folder)
            row->addStretch();
    }
    column->addWidget(bottom);
    for (auto id : {Area, Record})
        actions[id]->installEventFilter(this);
    quick->hide();
    refresh();
}

bool QuickPanel::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::Resize || event->type() == QEvent::Move)
        positionOptions();
    return QWidget::eventFilter(object, event);
}

void QuickPanel::positionOptions()
{
    for (auto main : {Area, Record})
    {
        const auto box = actions[main]->geometry();
        const bool narrow = box.width() < 350;
        int x = box.x() + (narrow ? 14 : 25);
        const auto group = main == Area ? QList<Action>{Entire, Long, Timed} : QList<Action>{FullRecord, RecordSettings};
        for (auto id : group)
        {
            const int w = (id == Long ? 62 : 76) - (narrow ? 8 : 0);
            actions[id]->setGeometry(x, box.bottom() - 51, w, 32);
            x += w + (narrow ? 5 : 8);
        }
    }
}

QHBoxLayout *QuickPanel::content() const
{
    return static_cast<QHBoxLayout *>(full->layout());
}

QToolButton *QuickPanel::addTool(Glyph glyph, QString name, std::function<void()> trigger)
{
    // Group screen tools, daily utilities and app management without fixed column widths.
    if (glyph == Glyph::Alarm || glyph == Glyph::Settings)
    {
        auto *divider = new QFrame;
        divider->setObjectName("deskToolBarDivider");
        divider->setFixedSize(1, 44);
        dock->addWidget(divider, 0, Qt::AlignVCenter);
    }
    auto *b = new QToolButton;
    b->setText(name);
    b->setAccessibleName(name);
    b->setCursor(Qt::PointingHandCursor);
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setIcon(quickToolIcon(glyph));
    b->setIconSize({40, 40});
    b->setObjectName("quickTool");
    b->setFocusPolicy(Qt::StrongFocus);
    b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    b->setFixedHeight(84);
    dock->addWidget(b, 1, Qt::AlignVCenter);
    tools.insert(b, glyph);
    connect(b, &QToolButton::clicked, this, std::move(trigger));
    return b;
}

void QuickPanel::bindFooter(std::function<void()> openDirectory, std::function<void()> system)
{
    connect(folder, &QPushButton::clicked, this, std::move(openDirectory));
    connect(metrics, &QPushButton::clicked, this, std::move(system));
    metrics->setAccessibleName("系统信息");
}

void QuickPanel::setFolder(const QString &path)
{
    QDir dir(path);
    const QString leaf = dir.dirName();
    const bool nested = dir.cdUp() && !dir.dirName().isEmpty();
    const QString label = nested ? dir.dirName() + "   /   " + leaf : QDir::toNativeSeparators(path);
    folder->setText(folder->fontMetrics().elidedText(label, Qt::ElideMiddle, 244).replace("&", "&&"));
    folder->setAccessibleName("打开保存目录 " + path);
}

void QuickPanel::setMonitoring(bool enabled)
{
    metrics->setVisible(enabled);
    history.clear();
    latestMetrics = "CPU   —      内存   —";
    metrics->setText(latestMetrics);
    update();
}

void QuickPanel::sample(const SystemSample &s)
{
    auto pct = [](double n) { return n < 0 ? QStringLiteral("—") : QString::number(qRound(n)) + "%"; };
    latestMetrics = QString("CPU   %1      内存   %2").arg(pct(s.cpu), pct(s.memory));
    if (s.cpu >= 0)
    {
        history.append(s.cpu);
        if (history.size() > 30)
            history.removeFirst();
    }
    if (active && isVisible() && !window()->isMinimized())
    {
        metrics->setText(latestMetrics);
        update(width() - 100, height() - 48, 80, 40);
    }
}

void QuickPanel::refresh()
{
    mode->setText(active ? "展开面板" : "快拍模式");
    mode->setIcon(PanelStyle::icon(active ? Glyph::Panel : Glyph::Screenshot, false,
                                   PanelStyle::tokens().link));
    mode->setAccessibleName(mode->text());
    title->refreshIcons();
    metrics->setText(latestMetrics);
    folder->setIcon(PanelStyle::icon(Glyph::Folder));
    update();
}

void QuickPanel::setQuick(bool enabled)
{
    if (active == enabled)
        return;
    if (enabled)
        expanded = window()->size();
    active = enabled;
    title->setFixedHeight(enabled ? 68 : 76);
    title->findChild<QLabel *>("pageTitle")->setVisible(!enabled);
    title->setStyleSheet(enabled ? QStringLiteral("QFrame#brand{background:transparent;border:0;}"
                                                  "QFrame#brand QLabel#appTitle{color:palette(text);}") : QString());
    full->setVisible(!enabled);
    quick->setVisible(enabled);
    refresh();
    const auto available = window()->screen()->availableGeometry();
    const int m = PanelStyle::panelShadowMargin * 2;
    const auto size = (enabled ? QSize(920 + m, 504 + m) : expanded).boundedTo(available.size());
    const auto center = window()->geometry().center();
    window()->resize(size);
    if (window()->isVisible())
    {
        auto pos = center - window()->rect().center();
        pos.setX(qBound(available.left(), pos.x(), qMax(available.left(), available.right() + 1 - window()->width())));
        pos.setY(qBound(available.top(), pos.y(), qMax(available.top(), available.bottom() + 1 - window()->height())));
        window()->move(pos);
        if (enabled)
            actions[Area]->setFocus(Qt::OtherFocusReason);
    }
}

void QuickPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (active)
        metrics->setText(latestMetrics);
}

void QuickPanel::paintEvent(QPaintEvent *event)
{
    if (!active)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto &t = PanelStyle::tokens();
    if (!metrics->isHidden() && history.size() > 1 && event->rect().bottom() >= height() - 48)
    {
        QPolygonF curve;
        for (int i = 0; i < history.size(); ++i)
            curve.append(QPointF(width() - 92 + i * 63. / (history.size() - 1), height() - 16 - history[i] * .26));
        p.setPen(QPen(t.link, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(curve);
    }
}

// While a job is running the tray switches back to the live control menu.
QMenu *QuickPanel::trayLauncher(std::function<void()> showPanel, std::function<void()> exit)
{
    auto *menu = new QMenu(this);
    menu->setObjectName("quickTray");
    PanelStyle::styleMenu(*menu);
    auto *surface = new QWidget;
    surface->setFixedWidth(356);
    auto *root = new QVBoxLayout(surface);
    root->setContentsMargins(6, 4, 6, 4);
    root->setSpacing(10);
    auto button = [menu, surface](QString name, std::function<void()> fn) {
        auto *b = new QPushButton(name, surface);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::StrongFocus);
        b->setFixedHeight(38);
        connect(b, &QPushButton::clicked, menu, [menu, fn] {
            menu->hide();
            QTimer::singleShot(0, menu, fn);
        });
        return b;
    };
    auto *headline = new QHBoxLayout;
    auto *logo = new QLabel;
    logo->setPixmap(window()->windowIcon().pixmap({26, 26}, devicePixelRatioF()));
    headline->addWidget(logo);
    auto *brand = new QLabel("简助手");
    brand->setObjectName("cardName");
    headline->addWidget(brand);
    headline->addStretch();
    headline->addWidget(button("打开主窗口  ↗", showPanel));
    root->addLayout(headline);
    auto *hero = new QHBoxLayout;
    root->addLayout(hero);
    class TrayCapture final : public QPushButton
    {
        QPushButton *source;
        bool video;
        void paintEvent(QPaintEvent *) override
        {
            QPainter p(this);
            p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
            QPainterPath mask;
            mask.addRoundedRect(rect(), 12, 12);
            p.setClipPath(mask);
            const auto &t = PanelStyle::tokens();
            QLinearGradient fill(0, height(), width(), 0);
            fill.setColorAt(0, t.base);
            fill.setColorAt(1, video ? (PanelStyle::darkTheme() ? QColor("#693644") : QColor("#ffddce")) : t.tintA);
            p.fillRect(rect(), fill);
            auto f = font();
            f.setBold(true);
            f.setPixelSize(16);
            p.setFont(f);
            p.setPen(t.text);
            p.drawText(14, 29, accessibleName());
            PanelStyle::icon(video ? Glyph::Video : Glyph::Screenshot, false, t.text)
                .paint(&p, QRect(width() - 37, 12, 22, 22));
            PanelStyle::paintShortcut(p, {14, 70, width() - 24, 21}, source->property("shortcutLabel").toString());
            if (hasFocus())
            {
                p.setPen(QPen(PanelStyle::tokens().link, 3));
                p.drawRoundedRect(rect().adjusted(2, 2, -2, -2), 10, 10);
            }
        }

      public:
        TrayCapture(QPushButton *target, bool record) : source(target), video(record)
        {
            setAccessibleName(video ? "区域录制" : "区域截图");
            setObjectName("trayCapture");
            setFixedHeight(104);
            setCursor(Qt::PointingHandCursor);
        }
    };
    for (auto id : {Area, Record})
    {
        auto *b = new TrayCapture(actions[id], id == Record);
        hero->addWidget(b, 1);
        connect(b, &QPushButton::clicked, menu, [menu, target = actions[id]] {
            menu->hide();
            QTimer::singleShot(0, target, &QPushButton::click);
        });
    }
    auto *grid = new QGridLayout;
    root->addLayout(grid);
    int cell = 0;
    auto add = [&](Glyph icon, const QString &name, std::function<void()> fn) {
        auto *b = button(name, fn);
        b->setObjectName("trayCommand");
        b->setProperty("deskGlyph", int(icon));
        grid->addWidget(b, cell / 2, cell % 2);
        ++cell;
    };
    add(Glyph::Fullscreen, "全屏截图", [this] { actions[Entire]->click(); });
    add(Glyph::LongShot, "长截图", [this] { actions[Long]->click(); });
    add(Glyph::Timer, "定时截图", [this] { actions[Timed]->click(); });
    add(Glyph::EntireRecord, "全屏录制", [this] { actions[FullRecord]->click(); });
    auto openTool = [showPanel](QToolButton *target, Glyph glyph) {
        return [target, glyph, showPanel] {
            target->click();
            // Screen pickers need an unobstructed desktop. Page shortcuts must restore the hidden panel.
            if (glyph != Glyph::Pin && glyph != Glyph::Pipette)
                showPanel();
        };
    };
    for (auto g : {Glyph::Pin, Glyph::Pipette, Glyph::Toolbox, Glyph::Memo, Glyph::Eye})
    {
        auto *target = tools.key(g == Glyph::Toolbox ? Glyph::Alarm : g);
        add(g, g == Glyph::Toolbox ? "工具箱" : target->text(), openTool(target, g));
    }
    add(Glyph::Folder, "保存目录", [this] { folder->click(); });
    auto *footer = new QHBoxLayout;
    root->addLayout(footer);
    footer->addStretch();
    footer->addWidget(button("设置", openTool(tools.key(Glyph::Settings), Glyph::Settings)));
    footer->addWidget(button("退出", exit));
    surface->setMinimumHeight(484);
    auto *entry = new QWidgetAction(menu);
    entry->setDefaultWidget(surface);
    menu->addAction(entry);
    connect(menu, &QMenu::aboutToShow, menu, [surface, menu] {
        if (menu->property("commandsStyled").toBool())
            return;
        menu->setProperty("commandsStyled", true);
        for (auto *b : surface->findChildren<QPushButton *>("trayCommand"))
            b->setIcon(PanelStyle::icon(Glyph(b->property("deskGlyph").toInt())));
        surface->setStyleSheet(
            PanelStyle::stylesheet() +
            "QPushButton#trayCapture{padding:0;min-height:104px;max-height:104px;}"
            "QPushButton{background:transparent;} QPushButton#trayCommand{text-align:left;padding-left:15px;}"
            "QPushButton:focus,QPushButton:hover{color:palette(link);background:palette(midlight);}");
    });
    return menu;
}
