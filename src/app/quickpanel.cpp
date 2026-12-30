#include "quickpanel.h"
#include "skyline.h"
#include "ui/actionscene.h"
#include "system/systemsampler.h"

namespace
{
using PanelStyle::Glyph;

// Keep the same visual landmarks in the quick panel and the screen-edge toolbar.
QIcon quickToolIcon(Glyph glyph)
{
    using Action = Skyline::Action;
    const auto artwork = [](Action action) { return QIcon(QPixmap::fromImage(Skyline::artwork(action))); };
    switch (glyph)
    {
    case Glyph::Pin: return artwork(Action::Pin);
    case Glyph::Pipette: return artwork(Action::Color);
    case Glyph::Alarm: return artwork(Action::Alarm);
    case Glyph::Memo: return artwork(Action::Memo);
    case Glyph::Eye: return artwork(Action::Health);
    case Glyph::Activity: return artwork(Action::System);
    default: break;
    }

    // Settings has no strip artwork. Match the strip's inset and keep white ink legible in both themes.
    QPixmap tile(144, 144);
    tile.fill(Qt::transparent);
    QPainter p(&tile);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient slate(0, 9, 0, 135);
    slate.setColorAt(0, QColor("#899ab3"));
    slate.setColorAt(1, QColor("#4e617e"));
    p.setPen(Qt::NoPen);
    p.setBrush(slate);
    p.drawRoundedRect(QRectF(9, 9, 126, 126), 32, 32);
    PanelStyle::icon(glyph, false, Qt::white).paint(&p, QRect(12, 12, 120, 120));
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
        if (isDown() || underMouse())
            p.fillRect(rect(), isDown() ? QColor(4, 17, 40, 55) : QColor(255, 255, 255, 18));
        p.save();
        const int reserve = width() < 416 ? 140 : 85;
        const qreal scale = qBound(.25, qMin(width() / 380., (height() - reserve) / 136.), 1.);
        p.translate(width() / 2., qMax(64. * scale, (height() - reserve) * .32));
        p.scale(scale, scale);
        PanelStyle::paintFinder(p, glyph, {}, true);
        p.restore();
        const int left = width() >= 405 ? 28 : 14;
        QFont f = font();
        f.setPixelSize(23);
        f.setBold(true);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRect(left, height() - 87, width() - left, 36), Qt::AlignVCenter, accessibleName());
        auto shortcut = property("shortcutLabel").toString();
        if (!shortcut.isEmpty())
            PanelStyle::paintShortcut(p, QRect(left, height() - 42, width() >= 416 ? 113 : width() - 70, 21), shortcut);
        else
        {
            f.setPixelSize(13);
            f.setBold(false);
            p.setFont(f);
            p.setPen(QColor("#d1e3f3"));
            p.drawText(QRect(left, height() - 42, 118, 21), Qt::AlignVCenter,
                       glyph == Glyph::Video ? "框选录制范围" : "框选或标注");
        }
        p.translate(width() - 42, height() - 67);
        p.setBrush(underMouse() ? QColor(255,255,255,90) : QColor(255,255,255,43));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPoint(), 20, 20);
        p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(-6, 6, 6, -6);
        p.drawPolyline(QPolygonF{{-4, -6}, {6, -6}, {6, 4}});
        p.resetTransform();
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
        {
            p.setPen(QPen(Qt::white, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect().adjusted(6, 3, -6, -5), 12, 12);
        }
        if (!isEnabled())
            p.fillRect(rect(), QColor(8, 19, 40, 115));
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
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto *launch = new QHBoxLayout;
    launch->setSpacing(0);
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
        b->setFixedHeight(29);
        b->setCursor(Qt::PointingHandCursor);
        actions[id] = b;
    };
    add(Entire, "全屏截图");
    add(Long, "长截图");
    add(Timed, "定时截图");
    add(FullRecord, "全屏录制");
    add(RecordSettings, "录制设置");
    // Options form separate hit targets over the two launch surfaces.
    auto *shelf = new QWidget;
    shelf->setFixedHeight(110);
    dock = new QHBoxLayout(shelf);
    dock->setContentsMargins(PanelStyle::cardInset, PanelStyle::textGap, PanelStyle::cardInset, 0);
    dock->setSpacing(PanelStyle::textGap);
    column->addWidget(shelf);
    auto *bottom = new QWidget;
    bottom->setFixedHeight(56);
    auto *row = new QHBoxLayout(bottom);
    row->setContentsMargins(14, 6, 88, 6);
    for (auto *b : {folder, metrics})
    {
        b->setObjectName("quickFooter");
        b->setCursor(Qt::PointingHandCursor);
        row->addWidget(b);
        if (b == folder)
            row->addStretch();
    }
    column->addWidget(bottom);
    quick->hide();
    refresh();
}

void QuickPanel::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    const int half = width() / 2;
    const bool narrow = half < 416;
    const int y = height() - 166 - title->height() - (narrow ? 129 : 46);
    for (auto group : {QList<Action>{Entire, Long, Timed}, QList<Action>{FullRecord, RecordSettings}})
    {
        int x = (group.front() == Entire ? 0 : half) + (narrow ? 14 : 151);
        for (auto id : group)
        {
            const int w = id == Long ? 56 : 71;
            actions[id]->setGeometry(x, y, w, 29);
            x += w + 6;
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
    b->setIconSize({42, 42});
    b->setObjectName("quickTool");
    b->setFocusPolicy(Qt::StrongFocus);
    b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    b->setFixedHeight(72);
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
    metrics->setText("CPU   —      内存   —");
    update();
}

void QuickPanel::sample(const SystemSample &s)
{
    auto pct = [](double n) { return n < 0 ? QStringLiteral("—") : QString::number(qRound(n)) + "%"; };
    metrics->setText(QString("CPU   %1      内存   %2").arg(pct(s.cpu), pct(s.memory)));
    if (s.cpu >= 0)
    {
        history.append(s.cpu);
        if (history.size() > 30)
            history.removeFirst();
    }
    if (active)
        update(0, height() - 56, width(), 56);
}

void QuickPanel::refresh()
{
    mode->setText(active ? "展开面板" : "快拍模式");
    mode->setIcon(PanelStyle::icon(active ? Glyph::Panel : Glyph::Screenshot, false,
                                   active ? QColor(Qt::white) : PanelStyle::tokens().link));
    mode->setAccessibleName(mode->text());
    title->refreshIcons();
    if (active)
        for (auto *b : title->findChildren<QToolButton *>())
            if (b->property("deskGlyph").isValid())
                b->setIcon(PanelStyle::icon(Glyph(b->property("deskGlyph").toInt()), false, Qt::white));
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
    title->setFixedHeight(enabled ? 60 : 76);
    title->findChild<QLabel *>("pageTitle")->setVisible(!enabled);
    title->setStyleSheet(
        enabled ? QStringLiteral("QFrame#brand {background:transparent;} QLabel#appTitle {color:white;}"
                                 "QPushButton#quickSwitch {background:rgba(255,255,255,44);color:white;}"
                                 "QPushButton#quickSwitch:hover,QToolButton:hover {background:rgba(255,255,255,77);}")
                : QString());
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

void QuickPanel::paintEvent(QPaintEvent *)
{
    if (!active)
        return;
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const auto &t = PanelStyle::tokens();
    QPainterPath mask;
    mask.addRoundedRect(rect(), t.radiusPanel, t.radiusPanel);
    p.setClipPath(mask);
    const int h = height() - 166;
    PanelStyle::drawLandscape(p, PanelStyle::darkTheme(), QRectF(0, 0, width(), h),
                              QRectF(44, 0, 1812, PanelStyle::landscapeSize.height()));
    QLinearGradient shade(0, 0, 0, 106);
    shade.setColorAt(0, QColor(6, 25, 48, 167));
    shade.setColorAt(1, Qt::transparent);
    p.fillRect(QRect(0, 0, width(), 106), shade);
    if (width() < 832)
    {
        QLinearGradient lower(0, h - 175, 0, h - 68);
        lower.setColorAt(0, Qt::transparent);
        lower.setColorAt(.55, QColor(8, 27, 52, 166));
        lower.setColorAt(1, Qt::transparent);
        p.fillRect(0, h - 175, width(), 107, lower);
    }
    QLinearGradient fade(0, h - 122, 0, h);
    fade.setColorAt(0, Qt::transparent);
    fade.setColorAt(1, QColor(6, 23, 44, 160));
    p.fillRect(0, h - 122, width(), 122, fade);
    p.fillRect(0, h, width(), 110, t.surface);
    p.fillRect(0, h + 110, width(), 56, t.alternateBase);
    p.fillRect(22, h + 110, width() - 44, 1, t.divider);
    p.fillRect(width() / 2, 68, 1, qMax(0, h - 86), QColor(255, 255, 255, 70));
    if (!metrics->isHidden() && history.size() > 1)
    {
        QPolygonF curve;
        for (int i = 0; i < history.size(); ++i)
            curve.append(QPointF(width() - 86 + i * 63. / (history.size() - 1), height() - 16 - history[i] * .26));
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
            PanelStyle::drawLandscape(p, video, rect(), QRectF(0, 0, 1040, PanelStyle::landscapeSize.height()));
            p.fillRect(rect(), QColor(5, 20, 45, underMouse() ? 58 : 95));
            auto f = font();
            f.setBold(true);
            f.setPixelSize(16);
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(14, 29, accessibleName());
            PanelStyle::icon(video ? Glyph::Video : Glyph::Screenshot, false, Qt::white)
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
    connect(menu, &QMenu::aboutToShow, menu, [surface] {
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
