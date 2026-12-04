#include "releasepage.h"
#include "builtinplugins.h"
#include "ui/panelstyle.h"
#include "screenshotocr.h"
#include <QAccessible>
#include <QDesktopServices>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QShortcut>
#include <QTextLayout>
#include <algorithm>
#include <cmath>
#include <windows.h>

namespace
{
PanelStyle::Glyph pluginGlyph(const QString &id)
{
    using PanelStyle::Glyph;
    if (id == screenshotOcrId)
        return Glyph::TextScan;
    return id == "file-search" ? Glyph::Search : id == "batch-rename" ? Glyph::Rename : Glyph::Toolbox;
}

class PluginArtwork
{
  public:
    explicit PluginArtwork(const QJsonObject &plugin)
        : glyph(pluginGlyph(plugin.value("id").toString())),
          ink(readColor(plugin.value("iconColor").toString())),
          background(readColor(plugin.value("iconBackgroundColor").toString()))
    {
        const auto path = plugin.value("iconFile").toString();
        if (path.isEmpty())
            return;
        QImageReader reader(path, "png");
        const auto size = reader.size();
        if (size.isEmpty() || size.width() > 1024 || size.height() > 1024)
            return;
        if (size.width() > 128 || size.height() > 128)
            reader.setScaledSize(size.scaled(128, 128, Qt::KeepAspectRatio));
        image = reader.read();
        if (!image.isNull() && ink.isValid())
        {
            image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            QPainter painter(&image);
            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            painter.fillRect(image.rect(), ink);
        }
    }

    bool hasBackground() const { return background.isValid(); }

    QIcon icon(bool tile, const QPalette &palette, QColor defaultInk = {}) const
    {
        auto foreground = ink.isValid() ? ink : defaultInk;
        if (tile && image.isNull() && !ink.isValid() && !background.isValid() && PanelStyle::tokens().pluginTileTint)
        {
            return PanelStyle::icon(glyph, true, palette.color(QPalette::Link), palette.color(QPalette::Midlight));
        }
        if (!ink.isValid() && background.isValid() && image.isNull())
        {
            const auto linear = [](qreal channel) {
                return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
            };
            const auto luminance = 0.2126 * linear(background.redF()) +
                                   0.7152 * linear(background.greenF()) +
                                   0.0722 * linear(background.blueF());
            foreground = luminance > 0.179 ? QColor(Qt::black) : QColor(Qt::white);
        }
        return PanelStyle::icon(glyph, tile, foreground, background, image);
    }

  private:
    static QColor readColor(const QString &value)
    {
        return value.size() == 7 && value.startsWith('#') ? QColor(value) : QColor{};
    }

    PanelStyle::Glyph glyph;
    QColor ink, background;
    QImage image;
};
}

class PluginIconTile final : public QWidget
{
  public:
    PluginIconTile(const QJsonObject &plugin, bool installed, bool hasUpdate)
        : artwork(plugin), installed(installed), hasUpdate(hasUpdate)
    {
        updateArt();
        setObjectName("pluginItemIcon");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedSize(PanelStyle::iconTileSize + 12, PanelStyle::iconTileSize + 12);
        timer.setInterval(33);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!PanelStyle::motionEnabled())
            {
                timer.stop();
                phase = 0;
                level = targetLevel();
            }
            else
            {
                phase = std::fmod(phase + 0.16, 2.0 * std::acos(-1.0));
                const auto remaining = targetLevel() - level;
                level += qAbs(remaining) < 0.002 ? remaining : remaining * 0.26;
            }
            update();
        });
    }

    void setActivity(bool active, int progress)
    {
        const bool wasBusy = busy;
        busy = active;
        percent = progress;
        if (!busy || !PanelStyle::motionEnabled() || !isVisible())
        {
            timer.stop();
            level = targetLevel();
        }
        else
        {
            if (!wasBusy)
                level = targetLevel();
            if (!timer.isActive())
                timer.start();
        }
        update();
    }

  protected:
    void changeEvent(QEvent *event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange)
        {
            updateArt();
            update();
        }
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        setActivity(busy, percent);
    }

    void hideEvent(QHideEvent *event) override
    {
        timer.stop();
        QWidget::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto iconRect = rect().adjusted(6, 6, -6, -6);
        if (!busy && (installed || artwork.hasBackground()))
        {
            art.paint(&painter, iconRect);
            if (hasUpdate)
            {
                painter.setPen(QPen(palette().color(QPalette::Window), 2));
                painter.setBrush(palette().color(QPalette::Link));
                painter.drawEllipse(QPointF(iconRect.right() - 1, iconRect.top() + 1), 4.5, 4.5);
            }
            return;
        }

        QPainterPath tile;
        tile.addRoundedRect(PanelStyle::iconTileBounds.translated(iconRect.topLeft()),
                            PanelStyle::iconTileRadius, PanelStyle::iconTileRadius);
        if (busy)
        {
            paintWater(painter, tile);
            return;
        }

        painter.fillPath(tile, palette().color(QPalette::AlternateBase));
        art.paint(&painter, iconRect.adjusted(7, 7, -7, -7));
    }

  private:
    void updateArt()
    {
        art = artwork.icon(installed || artwork.hasBackground(), palette(),
                           installed ? QColor{} : palette().color(QPalette::Link));
    }

    double targetLevel() const { return percent < 0 ? 0.13 : percent / 100.0; }

    void paintWater(QPainter &painter, const QPainterPath &tile) const
    {
        const auto vessel = tile.boundingRect();
        const auto tint = palette().color(QPalette::Link);
        const auto water = palette().color(QPalette::Highlight);
        auto wave = [&](double offset, double height, double amplitude) {
            QPainterPath path;
            for (int point = 0; point <= 24; ++point)
            {
                const double x = point / 24.0;
                const QPointF position(vessel.left() + x * vessel.width(),
                    vessel.bottom() - height * vessel.height() + std::sin(x * 7.8 + offset) * amplitude);
                if (point == 0)
                    path.moveTo(position);
                else
                    path.lineTo(position);
            }
            path.lineTo(vessel.bottomRight());
            path.lineTo(vessel.bottomLeft());
            path.closeSubpath();
            return path;
        };
        const auto surface = wave(phase, level, 2.2);
        const auto ripple = wave(-phase + 1.1, level + 0.035, 2.1);
        QLinearGradient glass(vessel.topLeft(), vessel.bottomRight());
        glass.setColorAt(0, palette().color(QPalette::Base));
        glass.setColorAt(1, palette().color(QPalette::AlternateBase));
        QLinearGradient fill(vessel.topLeft(), vessel.bottomLeft());
        fill.setColorAt(0, water.lighter(105));
        fill.setColorAt(1, water.darker(129));

        painter.save();
        painter.setClipPath(tile);
        painter.fillRect(vessel, glass);
        QColor rippleInk = tint;
        rippleInk.setAlpha(91);
        painter.fillPath(ripple, rippleInk);
        painter.fillPath(surface, fill);
        auto font = painter.font();
        font.setBold(true);
        font.setPixelSize(13);
        painter.setFont(font);
        const auto text = percent < 0 ? QString("···") : QString::number(percent) + '%';
        const QFontMetricsF metrics(font);
        const auto bounds = metrics.tightBoundingRect(text);
        QPainterPath caption;
        caption.addText(vessel.center() - bounds.center(), font, text);
        painter.strokePath(caption, QPen(water.darker(220), 1.7,
                                        Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.fillPath(caption, Qt::white);
        painter.restore();
        QColor rim = tint;
        rim.setAlpha(142);
        painter.strokePath(tile, QPen(rim));
    }

    QIcon art;
    const PluginArtwork artwork;
    const bool installed, hasUpdate;
    QTimer timer;
    int percent = -1;
    double phase = 0.0, level = 0.0;
    bool busy = false;
};

namespace
{
constexpr int pluginItemMinimumWidth = 196;
constexpr int pluginGridSpacing = 16;
constexpr int updatePopupWidth = 508;
constexpr int updatePopupInset = 14;
constexpr int updateCardInset = 18;

QString helper()
{
    return qEnvironmentVariable("DESKTOOLS_RELEASE_HELPER");
}

QLabel *label(const QString &text, const char *style = nullptr)
{
    auto *widget = new QLabel(text);
    widget->setTextFormat(Qt::PlainText);
    widget->setWordWrap(true);
    if (style)
        widget->setObjectName(style);
    return widget;
}

QFrame *pluginDivider()
{
    auto *line = new QFrame;
    line->setObjectName("pluginDivider");
    line->setFixedHeight(1);
    return line;
}

QPushButton *actionButton(const QString &text, bool primary = false)
{
    auto *button = new QPushButton(text);
    if (primary)
        button->setObjectName("accent");
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QJsonObject pluginRow(const QJsonArray &rows, const QString &id)
{
    for (const auto &row : rows)
        if (row.toObject().value("id").toString() == id)
            return row.toObject();
    return {};
}

QString sizeLabel(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
}

QString pluginStateLabel(const QJsonObject &plugin)
{
    if (plugin.value("installed").toString().isEmpty())
        return "未安装";
    if (plugin.value("available").toString().isEmpty())
        return "已安装";
    return plugin.value("rollback").toBool() ? "可回退" : "有更新";
}

bool isHostFeature(const QJsonObject &plugin)
{
    return plugin.value("id").toString() == screenshotOcrId || plugin.value("launchMode").toString() == "host-feature";
}

bool canLaunchPlugin(const QJsonObject &plugin)
{
    return !isHostFeature(plugin) && plugin.value("canOpen").toBool();
}

QString pluginModeLabel(const QJsonObject &plugin)
{
    return isHostFeature(plugin) ? "功能扩展" : "独立启动";
}

QString pluginUsageHint(const QJsonObject &plugin)
{
    if (!isHostFeature(plugin))
        return {};
    const auto hint = plugin.value("usageHint").toString().trimmed();
    if (!hint.isEmpty())
        return hint;
    return plugin.value("id").toString() == screenshotOcrId ? "截图后，在截图工具栏点击「提取文字」。"
                                                           : "安装后，从简助手中对应的功能入口使用。";
}

QString pluginCategoryAndState(const QJsonObject &plugin)
{
    const auto category = plugin.value("category").toString();
    QStringList metadata{pluginModeLabel(plugin)};
    if (!category.isEmpty())
        metadata << category;
    metadata << pluginStateLabel(plugin);
    return metadata.join("  ·  ");
}

QString pluginVersionSummary(const QJsonObject &plugin)
{
    const auto installed = plugin.value("installed").toString();
    const auto available = plugin.value("available").toString();
    const auto required = plugin.value("required").toString();
    const bool rollback = plugin.value("rollback").toBool();
    QStringList version;
    if (!installed.isEmpty())
        version << "当前版本 " + installed;
    if (!available.isEmpty())
        version << (installed.isEmpty() ? "可用版本 " : rollback ? "可回退至 " : "可更新至 ") + available
                << sizeLabel(plugin.value("size").toInteger());
    if (!required.isEmpty())
        version << "适用主程序 " + required;
    return version.join("  ·  ");
}

QString pluginNotes(const QJsonObject &plugin)
{
    if (plugin.value("available").toString().isEmpty())
        return {};
    const auto notes = plugin.value("notes").toString().trimmed();
    return notes.isEmpty() ? QString("暂无版本说明。") : notes;
}

void focusProcess(qint64 pid)
{
    EnumWindows([](HWND window, LPARAM value) -> BOOL {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process != DWORD(value) || !IsWindowVisible(window) || GetWindow(window, GW_OWNER))
            return TRUE;
        if (IsIconic(window))
            ShowWindow(window, SW_RESTORE);
        if (!SetForegroundWindow(window))
        {
            FLASHWINFO flash{sizeof(FLASHWINFO), window, FLASHW_TRAY, 2, 0};
            FlashWindowEx(&flash);
        }
        return FALSE;
    }, LPARAM(pid));
}
}

class UpdatePopup final : public QWidget
{
  public:
    explicit UpdatePopup(QWidget *parent) : QWidget(parent, Qt::Popup)
    {
        setObjectName("updatePopup");
        setAccessibleName("版本更新");
        setAttribute(Qt::WA_NoMouseReplay);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        PanelStyle::roundWindow(*this, 14);
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        connect(escape, &QShortcut::activated, this, &QWidget::close);
    }

    void showFor(QWidget &trigger)
    {
        anchor = &trigger;
        openingPointer = QCursor::pos();
        entered = false;
        setScreen(PanelStyle::controlScreen(trigger));
        setStyleSheet(PanelStyle::stylesheet());
        ensurePolished();
        positionAtAnchor();
        show();
    }

  protected:
    bool event(QEvent *event) override
    {
        const bool handled = QWidget::event(event);
        if (event->type() == QEvent::LayoutRequest && isVisible() && anchor)
            positionAtAnchor();
        return handled;
    }

    void enterEvent(QEnterEvent *event) override
    {
        entered = geometry().contains(event->globalPosition().toPoint());
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        QWidget::leaveEvent(event);
        if (entered)
            close();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const auto point = event->globalPosition().toPoint();
        if (geometry().contains(point))
            entered = true;
        else if (entered || (!anchorBounds.contains(point) && !entryGap.contains(point)))
            close();
        QWidget::mouseMoveEvent(event);
    }

  private:
    void positionAtAnchor()
    {
        auto *monitor = PanelStyle::controlScreen(*anchor);
        const auto work = monitor->availableGeometry().adjusted(4, 4, -4, -4);
        anchorBounds = QRect(anchor->mapToGlobal(QPoint()), anchor->size());
        const int width = qMin(updatePopupWidth, work.width());
        const int height = layout()->totalHeightForWidth(width);
        auto bounds = PanelStyle::controlPopupBounds(*anchor, QSize(width, height < 0 ? sizeHint().height() : height), *monitor);
        const int rightAligned = anchorBounds.right() + 1 - bounds.width();
        const int left = anchorBounds.contains(openingPointer)
            ? qBound(anchorBounds.left(), openingPointer.x() - bounds.width() / 2, qMax(anchorBounds.left(), rightAligned))
            : rightAligned;
        bounds.moveLeft(qBound(work.left(), left, work.right() + 1 - bounds.width()));

        // The pointer can cross the gap from the banner before entering the popup.
        const int gapStart = qMin(bounds.bottom(), anchorBounds.bottom()) + 1;
        const int gapEnd = qMax(bounds.top(), anchorBounds.top());
        entryGap = QRect(bounds.left(), gapStart, bounds.width(), gapEnd - gapStart);
        if (geometry() != bounds)
            setGeometry(bounds);
    }

    QPointer<QWidget> anchor;
    QPoint openingPointer;
    QRect anchorBounds, entryGap;
    bool entered = false;
};

class PluginTitleLabel final : public QLabel
{
  public:
    explicit PluginTitleLabel(const QString &name) : title(name.simplified())
    {
        setObjectName("cardName");
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setText(title);
    }

  protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        elide();
    }
    void changeEvent(QEvent *event) override
    {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange)
            elide();
    }

  private:
    void elide()
    {
        const int width = contentsRect().width();
        if (width <= 0)
            return;
        QTextLayout layout(title, font());
        QTextOption wrap;
        wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(wrap);
        layout.beginLayout();
        auto line = layout.createLine();
        if (line.isValid())
            line.setLineWidth(width);
        layout.endLayout();
        const int length = line.isValid() ? line.textLength() : 0;
        const auto remainder = title.mid(length).trimmed();
        setText(remainder.isEmpty() ? title :
                title.left(length).trimmed() + '\n' + fontMetrics().elidedText(remainder, Qt::ElideRight, width));
    }

    const QString title;
};

ReleasePage::ReleasePage(QSettings &settings, std::function<bool()> restart,
                         std::function<void(const QString &)> notify, QWidget *parent)
    : QWidget(parent), settings(settings), restart(std::move(restart)), notify(std::move(notify))
{
    const auto shadow = PanelStyle::cardShadowMargins;
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    catalogView = new QWidget;
    root->addWidget(catalogView);
    auto *layout = new QVBoxLayout(catalogView);
    layout->setContentsMargins(PanelStyle::workspaceInset - shadow.left(), 8, PanelStyle::workspaceInset - shadow.right(), 14 - shadow.bottom());
    layout->setSpacing(12);
    auto *controls = new QVBoxLayout;
    controls->setContentsMargins(shadow.left(), 0, shadow.right(), 0);
    controls->setSpacing(10);
    layout->addLayout(controls);

    controls->addWidget(label("插件中心", "pageTitle"));

    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);
    search = new QLineEdit;
    search->setObjectName("pluginSearch");
    search->setPlaceholderText("搜索名称、分类或描述");
    search->setAccessibleName("搜索插件");
    search->setClearButtonEnabled(true);
    toolbar->addWidget(search, 1);
    catalogSpinner = PanelStyle::activityIndicator();
    catalogSpinner->hide();
    toolbar->addWidget(catalogSpinner);
    reload = actionButton("刷新目录");
    reload->setObjectName("pluginReload");
    reload->setMinimumWidth(104);
    toolbar->addWidget(reload);
    controls->addLayout(toolbar);
    auto *find = new QShortcut(QKeySequence::Find, this);
    find->setContext(Qt::WidgetWithChildrenShortcut);
    connect(find, &QShortcut::activated, search, [this] { search->setFocus(); search->selectAll(); });

    catalogStatus = label({}, "notice");
    catalogStatus->hide();
    controls->addWidget(catalogStatus);

    pluginCount = label({}, "muted");
    controls->addWidget(pluginCount);
    pluginScroll = new QScrollArea;
    pluginScroll->setAccessibleName("插件列表");
    pluginScroll->setFrameShape(QFrame::NoFrame);
    pluginScroll->setWidgetResizable(true);
    pluginScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pluginScroll->viewport()->installEventFilter(this);
    auto *pluginBody = new QWidget;
    auto *results = new QVBoxLayout(pluginBody);
    results->setContentsMargins(0, 6, 0, shadow.bottom());
    results->setSpacing(14);
    const auto addSection = [results, shadow](PluginSection &section, const QString &title, const char *objectName) {
        section.container = new QWidget;
        section.container->setObjectName(objectName);
        section.container->setAccessibleName(title);
        section.container->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        auto *layout = new QVBoxLayout(section.container);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        auto *heading = new QHBoxLayout;
        heading->setContentsMargins(shadow.left(), 0, shadow.right(), 0);
        heading->setSpacing(12);
        heading->addWidget(label(title, "section"));
        heading->addWidget(pluginDivider(), 1);
        layout->addLayout(heading);
        section.cards = new QWidget;
        section.cards->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        section.grid = new QGridLayout(section.cards);
        // Graphics effects render within this widget, including beyond each card's edges.
        section.grid->setContentsMargins(shadow);
        section.grid->setSpacing(pluginGridSpacing);
        layout->addWidget(section.cards);
        section.empty = label({}, "muted");
        section.empty->setContentsMargins(shadow.left(), 12, shadow.right(), 8);
        layout->addWidget(section.empty);
        results->addWidget(section.container);
    };
    addSection(installedSection, "已安装", "installedPlugins");
    addSection(uninstalledSection, "未安装", "uninstalledPlugins");
    emptyState = new QWidget;
    auto *emptyInset = new QVBoxLayout(emptyState);
    emptyInset->setContentsMargins(shadow);
    auto *emptyCard = PanelStyle::surfaceCard();
    emptyInset->addWidget(emptyCard);
    auto *empty = new QVBoxLayout(emptyCard);
    empty->setContentsMargins(20, 24, 20, 24);
    empty->setSpacing(8);
    emptyTitle = label({}, "section");
    emptyDetail = label({}, "muted");
    emptyTitle->setAlignment(Qt::AlignCenter);
    emptyDetail->setAlignment(Qt::AlignCenter);
    initialSpinner = PanelStyle::activityIndicator();
    initialSpinner->hide();
    empty->addWidget(initialSpinner, 0, Qt::AlignHCenter);
    empty->addWidget(emptyTitle);
    empty->addWidget(emptyDetail);
    emptyAction = actionButton({});
    empty->addWidget(emptyAction, 0, Qt::AlignHCenter);
    results->addWidget(emptyState);
    results->addStretch();
    pluginScroll->setWidget(pluginBody);
    pluginBody->setAutoFillBackground(false);
    pluginScroll->viewport()->setAutoFillBackground(false);
    layout->addWidget(pluginScroll, 1);

    drawerLayer = new QWidget(this);
    drawerLayer->hide();
    auto *scrim = new QPushButton(drawerLayer);
    scrim->setObjectName("pluginDrawerScrim");
    scrim->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    scrim->setFocusPolicy(Qt::NoFocus);
    auto *shadeLayout = new QVBoxLayout(drawerLayer);
    shadeLayout->setContentsMargins(0, 0, 0, 0);
    shadeLayout->addWidget(scrim);
    connect(scrim, &QPushButton::clicked, this, &ReleasePage::closePluginDetails);
    drawer = new QFrame(drawerLayer);
    drawer->setObjectName("pluginDrawer");
    drawer->setAccessibleName("插件详情");
    auto *detail = new QVBoxLayout(drawer);
    detail->setContentsMargins(20, 16, 20, 20);
    detail->setSpacing(14);
    drawerClose = new QToolButton;
    drawerClose->setObjectName("pluginIcon");
    drawerClose->setIcon(PanelStyle::icon(PanelStyle::Glyph::Close));
    drawerClose->setIconSize({18, 18});
    drawerClose->setFixedSize(36, 36);
    drawerClose->setAccessibleName("关闭插件详情");
    drawerClose->setToolTip("关闭插件详情");
    auto *identity = new QHBoxLayout;
    identity->setSpacing(12);
    drawerIcon = new QLabel;
    identity->addWidget(drawerIcon);
    drawerName = label({}, "featureName");
    identity->addWidget(drawerName, 1);
    identity->addWidget(drawerClose, 0, Qt::AlignTop);
    detail->addLayout(identity);
    drawerMetadata = label({}, "muted");
    detail->addWidget(drawerMetadata);
    detail->addWidget(pluginDivider());
    auto *detailScroll = new QScrollArea;
    detailScroll->setWidgetResizable(true);
    detailScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *detailBody = new QWidget;
    auto *copy = new QVBoxLayout(detailBody);
    copy->setContentsMargins(0, 4, 4, 4);
    copy->setSpacing(9);
    drawerUsageHeading = label("使用入口", "section");
    copy->addWidget(drawerUsageHeading);
    drawerUsage = label({});
    copy->addWidget(drawerUsage);
    drawerDescriptionHeading = label("插件说明", "section");
    copy->addWidget(drawerDescriptionHeading);
    drawerDescription = label({});
    copy->addWidget(drawerDescription);
    drawerNotesHeading = label("版本说明", "section");
    copy->addWidget(drawerNotesHeading);
    drawerNotes = label({}, "muted");
    copy->addWidget(drawerNotes);
    copy->addStretch();
    detailScroll->setWidget(detailBody);
    detailBody->setAutoFillBackground(false);
    detailScroll->viewport()->setAutoFillBackground(false);
    detail->addWidget(detailScroll, 1);
    drawerActivity = label({}, "muted");
    drawerActivity->hide();
    detail->addWidget(drawerActivity);
    drawerFooter = new QWidget;
    auto *footer = new QVBoxLayout(drawerFooter);
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(12);
    footer->addWidget(pluginDivider());
    auto *detailActions = new QHBoxLayout;
    detailActions->setSpacing(8);
    drawerAction = actionButton({}, true);
    drawerRemove = actionButton("卸载插件");
    drawerRemove->setProperty("destructive", true);
    detailActions->addWidget(drawerRemove);
    detailActions->addWidget(drawerAction, 1);
    footer->addLayout(detailActions);
    detail->addWidget(drawerFooter);
    drawerMotion = new QPropertyAnimation(drawer, "geometry", this);
    drawerMotion->setDuration(190);
    drawerMotion->setEasingCurve(QEasingCurve::OutCubic);
    connect(drawerMotion, &QPropertyAnimation::finished, this, [this] {
        if (!drawerOpen)
            finishClosingPluginDetails();
    });
    connect(drawerClose, &QToolButton::clicked, this, &ReleasePage::closePluginDetails);
    auto *dismiss = new QShortcut(QKeySequence(Qt::Key_Escape), drawer);
    dismiss->setContext(Qt::WidgetWithChildrenShortcut);
    connect(dismiss, &QShortcut::activated, this, &ReleasePage::closePluginDetails);
    connect(drawerAction, &QPushButton::clicked, this, [this] {
        const auto id = drawerPlugin.value("id").toString();
        if (cancelPluginDownload(id))
            return;
        const auto version = drawerPlugin.value("available").toString();
        if (!version.isEmpty())
            pluginAction("plugin-install", id, {version});
        else if (canLaunchPlugin(drawerPlugin))
        {
            closePluginDetails();
            pluginAction("plugin-open", id);
        }
    });
    connect(drawerRemove, &QPushButton::clicked, this, [this] {
        confirmUninstall(drawerPlugin.value("id").toString(), drawerPlugin.value("name").toString());
    });

    connect(search, &QLineEdit::textChanged, this, [this] { renderPlugins(true); });
    connect(reload, &QPushButton::clicked, this, &ReleasePage::refresh);
    connect(emptyAction, &QPushButton::clicked, this, &ReleasePage::refresh);
    renderPlugins();
    readInstalledScreenshotOcr();
}

void ReleasePage::activate()
{
    if (helper().isEmpty())
        return;
    if (!pluginProcess && !drawerOpen)
        refresh();
}

ReleasePage::~ReleasePage()
{
    for (auto *process : findChildren<QProcess *>(QString{}, Qt::FindDirectChildrenOnly))
        disconnect(process, nullptr, this, nullptr);
}

QProcess *ReleasePage::run(const QStringList &args, Completion done, Progress progress)
{
    auto *process = new QProcess(this);
    process->setProgram(helper());
    process->setArguments(args);
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    auto drain = [process, progress] {
        while (process->canReadLine())
        {
            const auto response = QJsonDocument::fromJson(process->readLine()).object();
            if (response.value("progress").toDouble(-1) >= 0 || !response.value("phase").toString().isEmpty())
            {
                if (progress)
                    progress(response);
            }
            else if (response.contains("ok"))
                process->setProperty("result", response.toVariantMap());
        }
    };
    auto complete = [this, process, done = std::move(done), drain]() {
        if (process->property("completed").toBool())
            return;
        process->setProperty("completed", true);
        drain();
        auto response = QJsonObject::fromVariantMap(process->property("result").toMap());
        if (response.isEmpty())
            response = {{"ok", false}, {"message", "无法启动插件与更新助手，请重新打开简助手后重试。"}};
        if (pluginProcess == process)
            pluginProcess = nullptr;
        process->deleteLater();
        done(response);
    };
    connect(process, &QProcess::readyReadStandardOutput, this, drain);
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, complete);
    connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            complete();
    });
    QTimer::singleShot(0, process, [process] { process->start(); });
    return process;
}

void ReleasePage::readInstalledScreenshotOcr()
{
    if (helper().isEmpty())
        return;
    if (pluginProcess)
    {
        QTimer::singleShot(700, this, &ReleasePage::readInstalledScreenshotOcr);
        return;
    }
    pluginProcess = run({"plugins", qApp->applicationVersion(), "offline"}, [this](const QJsonObject &response) {
        if (response.value("ok").toBool())
            ocrInstalled = pluginRow(response.value("plugins").toArray(), screenshotOcrId).value("canOpen").toBool();
        else if (response.value("message").toString() == "另一个安装或更新任务正在进行，请稍后重试。")
        {
            // The update helper may still hold its lock while this version acknowledges startup.
            QTimer::singleShot(700, this, &ReleasePage::readInstalledScreenshotOcr);
            return;
        }
        if (isVisible())
            refresh();
    });
}

void ReleasePage::refresh()
{
    if (catalogLoading || helper().isEmpty())
        return;
    catalogLoading = true;
    run({"plugins", qApp->applicationVersion(), "online"}, [this, revision = pluginRevision](const QJsonObject &response) {
        catalogLoading = false;
        if (revision != pluginRevision)
        {
            updatePluginControls();
            return;
        }
        const bool firstLoad = !hasCatalog;
        hasCatalog = true;
        const bool ok = response.value("ok").toBool();
        const auto text = response.value("message").toString();
        const bool wasUnavailable = catalogUnavailable;
        catalogUnavailable = !ok || !text.isEmpty();
        auto rows = response.value("plugins").toArray();
        const bool changed = ok && (!catalogUnavailable || plugins.isEmpty()) && rows != plugins;
        if (changed)
        {
            plugins = std::move(rows);
            ocrInstalled = pluginRow(plugins, screenshotOcrId).value("canOpen").toBool();
        }
        message(catalogStatus, text);
        if (firstLoad || changed || (plugins.isEmpty() && wasUnavailable != catalogUnavailable))
            renderPlugins();
        else
            updatePluginControls();
    });
    if (hasCatalog)
        updatePluginControls();
    else
        renderPlugins();
}

void ReleasePage::renderPlugins(bool resetScroll)
{
    const int scrollPosition = pluginScroll->verticalScrollBar()->value();
    itemControls.clear();
    for (auto *section : {&installedSection, &uninstalledSection})
    {
        section->items.clear();
        while (auto *item = section->grid->takeAt(0))
        {
            delete item->widget();
            delete item;
        }
    }
    const QString query = search->text().simplified();
    const QStringList terms = query.split(' ', Qt::SkipEmptyParts);
    QList<QJsonObject> installed, uninstalled;
    for (const auto &item : plugins)
    {
        const auto plugin = item.toObject();
        QStringList fields{pluginModeLabel(plugin)};
        for (const auto *field : {"name", "category", "description", "id"})
            fields.append(plugin.value(field).toString());
        const auto searchable = fields.join(' ');
        if (std::all_of(terms.begin(), terms.end(), [&searchable](const QString &term) {
                return searchable.contains(term, Qt::CaseInsensitive);
            }))
            (plugin.value("installed").toString().isEmpty() ? uninstalled : installed).append(plugin);
    }
    const bool catalogReady = hasCatalog && (!catalogUnavailable || !plugins.isEmpty());
    const bool noMatches = catalogReady && !query.isEmpty() && installed.isEmpty() && uninstalled.isEmpty();
    const bool showSections = catalogReady && !noMatches;
    const auto populate = [this, showSections](PluginSection &section, const QList<QJsonObject> &rows,
                                              const QString &emptyText) {
        for (const auto &plugin : rows)
            section.items.append(makePluginItem(plugin, section.cards));
        section.empty->setText(emptyText);
        section.empty->setVisible(rows.isEmpty());
        section.cards->setVisible(!rows.isEmpty());
        section.container->setVisible(showSections);
    };
    populate(installedSection, installed, query.isEmpty() ? "暂无已安装插件" : "没有匹配的已安装插件");
    populate(uninstalledSection, uninstalled, query.isEmpty() ? "暂无未安装插件" : "没有匹配的未安装插件");
    pluginCount->setText(QString("找到 %1 个插件").arg(installed.size() + uninstalled.size()));
    pluginCount->setVisible(showSections && !query.isEmpty());
    emptyState->setVisible(!showSections);
    QString title, detail, action;
    if (helper().isEmpty())
    {
        title = "插件目录不可用";
        detail = "请使用带插件中心的测试版或安装版。";
    }
    else if (catalogLoading && !hasCatalog)
    {
        title = "正在加载插件";
        detail = "正在读取本机插件并连接插件目录。";
    }
    else if (noMatches)
    {
        title = "未找到匹配的插件";
        detail = "试试更短的关键词。";
    }
    else if (catalogUnavailable)
    {
        title = "暂时无法获取插件";
        detail = "请检查网络连接后刷新目录。";
        action = "重新刷新";
    }
    else
    {
        title = "暂无可用插件";
        detail = "有新插件发布后，可以在这里找到。";
    }
    emptyTitle->setText(title);
    emptyDetail->setText(detail);
    emptyAction->setText(action);
    emptyAction->setVisible(!action.isEmpty());
    pluginColumns = 0;
    arrangePluginItems();
    pluginScroll->verticalScrollBar()->setValue(resetScroll ? 0 : scrollPosition);
    updatePluginControls();
    if (drawerOpen)
    {
        const auto id = drawerPlugin.value("id").toString();
        const auto latest = pluginRow(plugins, id);
        if (!latest.isEmpty())
            showPluginDetails(latest);
        else
            closePluginDetails();
    }
}

QWidget *ReleasePage::makePluginItem(const QJsonObject &plugin, QWidget *parent)
{
    const auto name = plugin.value("name").toString();
    const auto id = plugin.value("id").toString();
    const auto version = plugin.value("available").toString();
    const bool installed = !plugin.value("installed").toString().isEmpty();
    const bool canLaunch = canLaunchPlugin(plugin);
    const bool hasUpdate = installed && !version.isEmpty() && !plugin.value("rollback").toBool();
    auto *item = PanelStyle::surfaceCard();
    item->setParent(parent);
    item->setObjectName("pluginItem");
    item->setMinimumWidth(pluginItemMinimumWidth);
    item->setFixedHeight(80);
    auto *layers = new QGridLayout(item);
    layers->setContentsMargins(0, 0, 0, 0);
    ItemControls controls;
    controls.state = pluginCategoryAndState(plugin);
    controls.canLaunch = canLaunch;
    controls.primary = actionButton({});
    controls.primary->setObjectName("pluginCardTarget");
    controls.primary->setProperty("deskHoverDelegated", true);
    controls.primary->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    controls.primary->setAccessibleName((canLaunch ? "打开 " : "查看详情 ") + name);
    layers->addWidget(controls.primary, 0, 0);

    auto *content = new QHBoxLayout;
    content->setContentsMargins(10, 8, 12, 8);
    content->setSpacing(8);
    controls.icon = new PluginIconTile(plugin, installed, hasUpdate);
    content->addWidget(controls.icon, 0, Qt::AlignVCenter);
    auto *identity = new QVBoxLayout;
    identity->setSpacing(2);
    identity->setAlignment(Qt::AlignVCenter);
    identity->addWidget(new PluginTitleLabel(name));
    const QString displayVersion = installed ? plugin.value("installed").toString() : version;
    const auto caption = isHostFeature(plugin) ? pluginModeLabel(plugin) :
                         displayVersion.isEmpty() ? QString{} : "v" + displayVersion;
    if (!caption.isEmpty())
    {
        auto *detail = label(caption, "metricDetail");
        detail->setAttribute(Qt::WA_TransparentForMouseEvents);
        identity->addWidget(detail);
    }
    content->addLayout(identity, 1);
    controls.details = actionButton("详情");
    controls.details->setObjectName("pluginDetail");
    controls.details->setMinimumWidth(48);
    controls.details->setAccessibleName("插件详情 " + name);
    content->addWidget(controls.details, 0, Qt::AlignVCenter);
    layers->addLayout(content, 0, 0);
    controls.primary->lower();
    QWidget::setTabOrder(controls.primary, controls.details);

    connect(controls.details, &QPushButton::clicked, this, [this, plugin] { showPluginDetails(plugin); });
    connect(controls.primary, &QPushButton::clicked, this, [this, canLaunch, id, plugin] {
        if (canLaunch)
            pluginAction("plugin-open", id);
        else
            showPluginDetails(plugin);
    });
    itemControls.insert(id, controls);
    return item;
}

QRect ReleasePage::drawerBounds(bool open) const
{
    const QRect area = drawerLayer->rect();
    const int extent = qMin(360, qMax(0, area.width() - 18));
    return QRect(open ? area.width() - extent : area.width(), 0, extent, area.height());
}

void ReleasePage::showPluginDetails(const QJsonObject &plugin)
{
    drawerPlugin = plugin;
    const auto installed = plugin.value("installed").toString();

    updateDrawerArtwork();
    drawerName->setText(plugin.value("name").toString());
    const auto usage = pluginUsageHint(plugin);
    drawerUsageHeading->setVisible(!usage.isEmpty());
    message(drawerUsage, usage);
    const auto description = plugin.value("description").toString().trimmed();
    drawerDescriptionHeading->setVisible(!description.isEmpty());
    message(drawerDescription, description);
    auto metadata = pluginCategoryAndState(plugin);
    const auto version = pluginVersionSummary(plugin);
    if (!version.isEmpty())
        metadata += '\n' + version;
    drawerMetadata->setText(metadata);
    const auto notes = pluginNotes(plugin);
    drawerNotesHeading->setText(installed.isEmpty() ? "版本说明" : "新版本说明");
    drawerNotesHeading->setVisible(!notes.isEmpty());
    message(drawerNotes, notes);
    updateDrawerControls();
    if (drawerOpen)
        return;

    const bool alreadyVisible = drawerLayer->isVisible();
    drawerMotion->stop();
    previousDrawerFocus = QApplication::focusWidget();
    drawerOpen = true;
    drawerLayer->setGeometry(rect());
    if (!alreadyVisible)
        drawer->setGeometry(drawerBounds(false));
    drawerLayer->show();
    drawerLayer->raise();
    drawer->raise();
    drawerClose->setFocus();
    catalogView->setEnabled(false);
    if (!PanelStyle::motionEnabled())
        drawer->setGeometry(drawerBounds(true));
    else
    {
        drawerMotion->setStartValue(drawer->geometry());
        drawerMotion->setEndValue(drawerBounds(true));
        drawerMotion->start();
    }
}

void ReleasePage::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && drawerOpen)
        updateDrawerArtwork();
}

void ReleasePage::updateDrawerArtwork()
{
    drawerIcon->setPixmap(PluginArtwork(drawerPlugin).icon(true, palette()).pixmap(QSize(52, 52), devicePixelRatioF()));
    drawerClose->setIcon(PanelStyle::icon(PanelStyle::Glyph::Close, false, PanelStyle::tokens().iconInk));
}

void ReleasePage::updateDrawerControls()
{
    const auto id = drawerPlugin.value("id").toString();
    const bool installed = !drawerPlugin.value("installed").toString().isEmpty();
    const bool available = !drawerPlugin.value("available").toString().isEmpty();
    const auto activity = activityByPlugin.value(id);
    const bool busy = !activePlugin.isEmpty();
    const bool canCancel = activePlugin == id && activity.cancel;
    drawerAction->setText(canCancel ? "取消下载" : !available ? "打开插件" :
                          !installed ? "下载安装" : drawerPlugin.value("rollback").toBool() ? "回退版本" : "更新插件");
    const bool actionVisible = available || canLaunchPlugin(drawerPlugin) || canCancel;
    const bool actionEnabled = !busy || canCancel;
    if ((drawerAction->hasFocus() && (!actionVisible || !actionEnabled)) || (drawerRemove->hasFocus() && (busy || !installed)))
        drawerClose->setFocus();
    drawerAction->setEnabled(actionEnabled);
    drawerAction->setVisible(actionVisible);
    drawerRemove->setEnabled(!busy);
    drawerRemove->setVisible(installed);
    drawerFooter->setVisible(actionVisible || installed);
    message(drawerActivity, activity.text);
}

void ReleasePage::closePluginDetails()
{
    if (!drawerOpen)
        return;
    drawerOpen = false;
    drawerMotion->stop();
    if (PanelStyle::motionEnabled())
    {
        drawerMotion->setStartValue(drawer->geometry());
        drawerMotion->setEndValue(drawerBounds(false));
        drawerMotion->start();
    }
    else
        finishClosingPluginDetails();
}

void ReleasePage::finishClosingPluginDetails()
{
    drawerLayer->hide();
    catalogView->setEnabled(true);
    QWidget *focus = previousDrawerFocus;
    if (!focus || !focus->isEnabled())
        focus = itemControls.value(drawerPlugin.value("id").toString()).details;
    if (!focus || !focus->isEnabled())
        focus = search;
    focus->setFocus();
}

void ReleasePage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (drawerMotion)
    {
        drawerLayer->setGeometry(rect());
        const auto end = drawerBounds(drawerOpen);
        if (drawerMotion->state() == QAbstractAnimation::Running)
            drawerMotion->setEndValue(end);
        else
            drawer->setGeometry(end);
    }
}

void ReleasePage::confirmUninstall(const QString &id, const QString &name)
{
    QDialog dialog(this);
    dialog.setWindowTitle("卸载插件");
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setObjectName("panel");
    PanelStyle::roundWindow(dialog, 16);
    PanelStyle::styleDialog(dialog);

    constexpr int shadow = PanelStyle::panelShadowMargin;
    dialog.setMinimumWidth(380 + 2 * shadow);
    auto *content = new QVBoxLayout(&dialog);
    content->setContentsMargins(20 + shadow, 18 + shadow, 20 + shadow, 18 + shadow);
    content->setSpacing(12);
    content->addWidget(label(dialog.windowTitle(), "featureName"));
    content->addWidget(label(QString("卸载「%1」？").arg(name)));

    auto *options = PanelStyle::surfaceCard();
    auto *optionRow = new QHBoxLayout(options);
    optionRow->setContentsMargins(12, 8, 12, 8);
    auto *copy = new QVBoxLayout;
    copy->setSpacing(3);
    const QString clearText = "同时删除设置和数据";
    copy->addWidget(label(clearText));
    auto *hint = label("默认保留该插件的设置和数据。", "muted");
    copy->addWidget(hint);
    optionRow->addLayout(copy, 1);
    auto *clear = PanelStyle::toggle(clearText);
    clear->setAccessibleDescription(hint->text());
    optionRow->addWidget(clear);
    content->addWidget(options);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *cancel = actionButton("取消");
    auto *confirm = actionButton("卸载");
    confirm->setProperty("destructive", true);
    buttons->addWidget(cancel);
    buttons->addWidget(confirm);
    content->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(confirm, &QPushButton::clicked, &dialog, &QDialog::accept);
    QWidget::setTabOrder(clear, cancel);
    QWidget::setTabOrder(cancel, confirm);
    cancel->setDefault(true);
    cancel->setFocus();
    if (dialog.exec() == QDialog::Accepted)
        pluginAction("plugin-uninstall", id, {clear->isChecked() ? "remove" : "keep"});
}

void ReleasePage::arrangePluginItems()
{
    // Keep the column count stable as the vertical scrollbar appears or disappears.
    const auto margins = PanelStyle::cardShadowMargins;
    const int scrollbar = pluginScroll->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, pluginScroll);
    const int width = pluginScroll->width() - margins.left() - margins.right() - scrollbar;
    const int columns = qMax(1, (width + pluginGridSpacing) / (pluginItemMinimumWidth + pluginGridSpacing));
    if (pluginColumns == columns)
        return;
    pluginColumns = columns;
    for (auto *section : {&installedSection, &uninstalledSection})
    {
        while (auto *item = section->grid->takeAt(0))
            delete item;
        for (int index = 0; index < section->items.size(); ++index)
            section->grid->addWidget(section->items[index], index / columns, index % columns);
        for (int column = 0; column < qMax(columns, section->grid->columnCount()); ++column)
        {
            const bool active = column < columns;
            section->grid->setColumnStretch(column, active ? 1 : 0);
            section->grid->setColumnMinimumWidth(column, active ? pluginItemMinimumWidth : 0);
        }
    }
}

bool ReleasePage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == pluginScroll->viewport() && event->type() == QEvent::Resize && uninstalledSection.grid)
        arrangePluginItems();
    return QWidget::eventFilter(watched, event);
}

void ReleasePage::showPluginActivity(const QString &id, Activity activity)
{
    const bool changed = activityByPlugin.value(id).text != activity.text;
    activityByPlugin.insert(id, activity);
    updatePluginItem(id);
    updateDrawerControls();
    if (!changed || activity.text.isEmpty())
        return;

    QWidget *announcement = itemControls.value(id).primary;
    if (drawerOpen && drawerPlugin.value("id").toString() == id)
        announcement = drawerActivity;
    else if (!activity.busy)
    {
        const auto name = pluginRow(plugins, id).value("name").toString();
        message(catalogStatus, name.isEmpty() ? activity.text : name + " · " + activity.text);
        announcement = catalogStatus;
    }
    if (announcement && announcement->isVisible())
    {
        QAccessibleEvent update(announcement, QAccessible::Alert);
        QAccessible::updateAccessibility(&update);
    }
}

void ReleasePage::updatePluginControls()
{
    reload->setEnabled(!catalogLoading && !helper().isEmpty());
    reload->setText(catalogLoading && hasCatalog ? "正在刷新…" : "刷新目录");
    catalogSpinner->setVisible(catalogLoading && emptyState->isHidden());
    initialSpinner->setVisible(catalogLoading && !emptyState->isHidden());
    emptyAction->setEnabled(!catalogLoading);
    updateDrawerControls();
    for (auto it = itemControls.cbegin(); it != itemControls.cend(); ++it)
        updatePluginItem(it.key());
}

void ReleasePage::updatePluginItem(const QString &id)
{
    const auto it = itemControls.constFind(id);
    if (it == itemControls.cend())
        return;
    const auto activity = activityByPlugin.value(id);
    it->primary->setEnabled(!it->canLaunch || activePlugin.isEmpty());
    QString description = activity.text.isEmpty() ? it->state : activity.text;
    if (activity.percent >= 0)
        description += " " + QString::number(activity.percent) + '%';
    it->primary->setAccessibleDescription(description);
    it->icon->setActivity(activity.busy, activity.percent);
}

bool ReleasePage::cancelPluginDownload(const QString &id)
{
    const auto activity = activityByPlugin.value(id);
    if (activePlugin != id || !pluginProcess || !activity.cancel)
        return false;
    pluginProcess->write("cancel\n");
    showPluginActivity(id, {"正在取消下载…", true, false, activity.percent});
    return true;
}

void ReleasePage::pluginAction(const QString &command, const QString &id, const QStringList &extra)
{
    if (pluginProcess || !activePlugin.isEmpty())
        return;
    if (command == "plugin-open" && !canLaunchPlugin(pluginRow(plugins, id)))
        return;
    if (auto *existing = openProcesses.value(id))
    {
        if (command == "plugin-open")
            focusProcess(existing->processId());
        else
            showPluginActivity(id, {"请先关闭插件窗口。"});
        return;
    }
    const bool install = command == "plugin-install";
    const bool uninstall = command == "plugin-uninstall";
    activePlugin = id;
    showPluginActivity(id, {install ? "正在准备下载…" :
                            uninstall ? "正在卸载插件…" : "正在打开插件…", true});
    updatePluginControls();
    pluginProcess = run(QStringList{command, qApp->applicationVersion(), id} + extra,
                        [this, install, uninstall, id, version = extra.value(0)](const QJsonObject &response) {
        const auto text = response.value("message").toString();
        if (!response.value("ok").toBool())
        {
            activePlugin.clear();
            showPluginActivity(id, {text.isEmpty() ? "插件操作失败，请重试。" : text});
            updatePluginControls();
            return;
        }
        if (install || uninstall)
        {
            ++pluginRevision;
            if (id == screenshotOcrId)
                ocrInstalled = !uninstall;
            refreshAfterAction(id, uninstall, version);
        }
        else
            openPlugin(id, response);
    }, [this, id, install](const QJsonObject &response) {
        if (!install || activityByPlugin.value(id).text == "正在取消下载…")
            return;
        const double progress = response.value("progress").toDouble(-1);
        const auto phase = response.value("phase").toString();
        if (phase == "install" || progress >= 1.0)
            showPluginActivity(id, {"校验安装…", true, false, 100});
        else
            showPluginActivity(id, {"下载中…", true, phase == "download",
                                    progress < 0 ? -1 : qMin(99, qRound(progress * 100))});
    });
}

void ReleasePage::refreshAfterAction(const QString &id, bool uninstall, const QString &version)
{
    showPluginActivity(id, {"同步状态…", true, false, activityByPlugin.value(id).percent});
    pluginProcess = run({"plugins", qApp->applicationVersion(), "online"},
                        [this, id, uninstall, version](const QJsonObject &response) {
        auto fallback = pluginRow(plugins, id);
        const bool updating = !fallback.value("installed").toString().isEmpty();
        const bool rollback = fallback.value("rollback").toBool();
        for (const auto *field : {"installed", "available", "required", "rollback", "size", "notes"})
            fallback.remove(field);
        fallback.insert("canOpen", !uninstall);
        if (!uninstall)
            fallback.insert("installed", version);

        const auto latest = response.value("plugins").toArray();
        auto refreshed = pluginRow(latest, id);
        if (response.value("ok").toBool() && response.value("message").toString().isEmpty())
            plugins = latest;
        else
        {
            // Keep the existing online catalog if refreshing it failed after changing local state.
            if (!refreshed.isEmpty())
                for (const auto *field : {"launchMode", "usageHint"})
                    if (fallback.contains(field))
                        refreshed.insert(field, fallback.value(field));
            for (qsizetype i = 0; i < plugins.size(); ++i)
                if (plugins.at(i).toObject().value("id").toString() == id)
                {
                    plugins.replace(i, refreshed.isEmpty() ? fallback : refreshed);
                    break;
                }
        }
        activePlugin.clear();
        const QString result = uninstall ? "已卸载" : rollback ? "回退完成" : updating ? "更新完成" : "安装完成";
        showPluginActivity(id, {result});
        renderPlugins();
    });
}

void ReleasePage::extractScreenshotText(QImage image, QWidget &owner)
{
    ScreenshotOcrDialog dialog(std::move(image), &owner);
    verifyScreenshotOcr(&dialog);
    dialog.exec();
}

void ReleasePage::verifyScreenshotOcr(ScreenshotOcrDialog *dialog)
{
    if (pluginProcess)
    {
        QTimer::singleShot(120, dialog, [this, dialog] { verifyScreenshotOcr(dialog); });
        return;
    }
    run({"plugin-open", qApp->applicationVersion(), screenshotOcrId},
        [dialog = QPointer<ScreenshotOcrDialog>(dialog)](const QJsonObject &response) {
        if (!dialog)
            return;
        const auto program = response.value("program").toString();
        if (response.value("ok").toBool() && !program.isEmpty())
            dialog->recognize(program);
        else
            dialog->showError(response.value("message").toString("无法打开截图 OCR，请在插件中心重新安装。"));
    });
}

void ReleasePage::openPlugin(const QString &id, const QJsonObject &response)
{
    const auto program = response.value("program").toString();
    const auto version = response.value("version").toString(pluginRow(plugins, id).value("installed").toString());
    const QString theme = PanelStyle::darkTheme() ? "dark" : "light";
    auto *process = new QProcess(qApp);
    openProcesses.insert(id, process);
    if (usesBuiltinPluginWindow(id, version))
    {
        process->setProgram(QCoreApplication::applicationFilePath());
        QStringList args{"--builtin-plugin", id, theme, "--data-dir", response.value("dataDir").toString()};
        args.append({"--theme-style", PanelStyle::themeKey(PanelStyle::theme())});
        if (PanelStyle::softGlow())
            args.append("--soft-glow");
        process->setArguments(args);
    }
    else
    {
        process->setProgram(program);
        process->setArguments({"--data-dir", response.value("dataDir").toString(), "--theme", theme});
        process->setWorkingDirectory(QFileInfo(program).absolutePath());
    }
    connect(process, &QProcess::started, this, [this, id] {
        activePlugin.clear();
        showPluginActivity(id, {});
        updatePluginControls();
    });
    connect(process, &QProcess::errorOccurred, this, [this, id, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
        {
            openProcesses.remove(id);
            activePlugin.clear();
            showPluginActivity(id, {"无法启动插件。"});
            updatePluginControls();
            process->deleteLater();
        }
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, id, process](int code, QProcess::ExitStatus result) {
        openProcesses.remove(id);
        if (result != QProcess::NormalExit || code != 0)
            showPluginActivity(id, {"插件异常退出。"});
        process->deleteLater();
    });
    process->start();
}

QFrame *ReleasePage::makeUpdateCard(UpdateView &view, bool details)
{
    auto *card = PanelStyle::surfaceCard();
    auto *content = new QVBoxLayout(card);
    content->setContentsMargins(updateCardInset, 12, updateCardInset, 12);
    content->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    auto *icon = new QLabel;
    icon->setPixmap(PanelStyle::icon(PanelStyle::Glyph::Refresh, true).pixmap(QSize(40, 40), card->devicePixelRatioF()));
    header->addWidget(icon);
    auto *version = new QVBoxLayout;
    version->setSpacing(2);
    version->addWidget(label("版本更新", "section"));
    view.version = label("当前版本 " + qApp->applicationVersion(), "muted");
    version->addWidget(view.version);
    header->addLayout(version, 1);
    view.check = actionButton("检查更新");
    view.check->setObjectName("updateCheck");
    view.apply = actionButton("下载更新", true);
    for (auto *button : {view.check, view.apply})
    {
        button->setProperty("updateAction", true);
        header->addWidget(button);
    }
    view.apply->hide();
    content->addLayout(header);

    auto *statusPanel = new QFrame;
    statusPanel->setObjectName("updateStatusPanel");
    auto *statusLayout = new QVBoxLayout(statusPanel);
    statusLayout->setContentsMargins(12, 8, 12, 8);
    statusLayout->setSpacing(6);
    auto *feedback = new QHBoxLayout;
    feedback->setSpacing(6);
    view.spinner = PanelStyle::activityIndicator();
    view.spinner->hide();
    view.status = label({}, "updateStatus");
    feedback->addWidget(view.spinner);
    feedback->addWidget(view.status, 1);
    statusLayout->addLayout(feedback);

    view.progressRow = new QWidget;
    auto *progress = new QHBoxLayout(view.progressRow);
    progress->setContentsMargins(0, 0, 0, 0);
    progress->setSpacing(8);
    view.progress = new QProgressBar;
    view.progress->setObjectName("updateProgress");
    view.progress->setAccessibleName("更新下载进度");
    view.progress->setTextVisible(false);
    view.progress->setFixedHeight(6);
    view.percent = label({}, "updatePercent");
    view.percent->setWordWrap(false);
    view.percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    view.percent->setMinimumWidth(view.percent->fontMetrics().horizontalAdvance("100%"));
    progress->addWidget(view.progress, 1);
    progress->addWidget(view.percent);
    statusLayout->addWidget(view.progressRow);
    view.progressRow->hide();
    content->addWidget(statusPanel);

    view.notesSection = new QWidget;
    auto *notes = new QVBoxLayout(view.notesSection);
    notes->setContentsMargins(0, 0, 0, 0);
    notes->setSpacing(4);
    notes->addWidget(label("更新说明", "section"));
    view.notes = label({}, "muted");
    if (details)
    {
        auto *scroll = new QScrollArea;
        view.notesScroll = scroll;
        scroll->setAccessibleName("更新说明");
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(view.notes);
        view.notes->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        view.notes->setAutoFillBackground(false);
        notes->addWidget(scroll);
    }
    else
        notes->addWidget(view.notes);
    content->addWidget(view.notesSection);
    view.notesSection->hide();
    view.warning = label({}, "updateWarning");
    content->addWidget(view.warning);
    view.warning->hide();

    connect(view.check, &QPushButton::clicked, this, [this] { checkUpdate(); });
    connect(view.apply, &QPushButton::clicked, this, [this, card] { updateAction(card->window()); });
    return card;
}

void ReleasePage::addUpdateSettings(QVBoxLayout *layout, std::function<void(const QString &, bool)> availabilityChanged)
{
    updateAvailabilityChanged = std::move(availabilityChanged);
    auto *card = makeUpdateCard(settingsUpdate, false);
    layout->addWidget(card);
    if (!qEnvironmentVariableIsSet("DESKTOOLS_INSTALLED") || helper().isEmpty())
    {
        settingsUpdate.check->setEnabled(false);
        setUpdateStatus("安装版支持在线更新。");
        return;
    }

    updatePopup = new UpdatePopup(window());
    auto *popupContent = new QVBoxLayout(updatePopup);
    popupContent->setContentsMargins(updatePopupInset, updatePopupInset, updatePopupInset, updatePopupInset);
    popupContent->addWidget(makeUpdateCard(detailUpdate, true));

    auto *content = static_cast<QVBoxLayout *>(card->layout());
    auto *divider = new QFrame;
    divider->setObjectName("updateDivider");
    divider->setFixedHeight(1);
    content->addWidget(divider);
    auto *preferences = new QHBoxLayout;
    preferences->setSpacing(8);
    auto *automatic = PanelStyle::toggle("自动检查更新");
    automatic->setChecked(settings.value("updates/automatic", true).toBool());
    connect(automatic, &QCheckBox::toggled, this,
            [this](bool checked) { settings.setValue("updates/automatic", checked); });
    preferences->addWidget(label("自动检查更新"), 1);
    preferences->addWidget(automatic);
    content->addLayout(preferences);

    const auto lastCheck = settings.value("updates/lastCheck").toDate();
    if (qEnvironmentVariableIsSet("DESKTOOLS_UPDATE_FAILED"))
        setUpdateStatus("更新未完成，已保留上一个可用版本。");
    else if (lastCheck.isValid())
        setUpdateStatus(QStringLiteral("上次检查：%1").arg(QLocale().toString(lastCheck, QLocale::ShortFormat)));
    else
        setUpdateStatus("尚未检查更新。");
    const auto saved = settings.value("updates/available").toStringList();
    if (saved.value(0) == qApp->applicationVersion())
        updateAvailabilityChanged(saved.value(1), saved.value(2) == "ready");
    else
        settings.remove("updates/available");

    QTimer::singleShot(4500, this, [this] {
        if (settings.value("updates/automatic", true).toBool() &&
            settings.value("updates/lastCheck").toDate() != QDate::currentDate())
            checkUpdate(true);
    });
}

void ReleasePage::reviewUpdate(QWidget &anchor)
{
    if (!updatePopup)
        return;
    updatePopup->showFor(anchor);
    if (detailUpdate.apply->isVisible() && detailUpdate.apply->isEnabled())
        detailUpdate.apply->setFocus(Qt::PopupFocusReason);
    else
        updatePopup->setFocus(Qt::PopupFocusReason);
    if (pendingUpdate.isEmpty())
        checkUpdate();
}

void ReleasePage::setUpdateBusy(bool busy)
{
    for (auto *view : {&settingsUpdate, &detailUpdate})
    {
        view->check->setEnabled(!busy);
        view->apply->setEnabled(!busy);
        view->spinner->setVisible(busy);
        view->progressRow->hide();
    }
}

void ReleasePage::checkUpdate(bool automatic)
{
    if (!settingsUpdate.check->isEnabled())
        return;
    setUpdateBusy(true);
    setUpdateStatus("正在检查更新…");
    run({"check"}, [this, automatic](const QJsonObject &response) {
        setUpdateBusy(false);
        if (!response.value("ok").toBool())
        {
            setUpdateStatus(response.value("message").toString("检查更新失败，请重试。"));
            return;
        }
        settings.setValue("updates/lastCheck", QDate::currentDate());
        showUpdate(response);
        if (automatic && !response.value("version").toString().isEmpty())
            notify("简助手有可用版本，打开主窗口即可查看更新。");
    });
}

void ReleasePage::showUpdate(const QJsonObject &response)
{
    pendingUpdate = response;
    const auto version = response.value("version").toString();
    const bool available = !version.isEmpty();
    const bool ready = response.value("ready").toBool();
    if (available)
        settings.setValue("updates/available", QStringList{qApp->applicationVersion(), version, ready ? QStringLiteral("ready") : QString{}});
    else
        settings.remove("updates/available");
    updateAvailabilityChanged(version, ready);
    const auto notes = available ? response.value("notes").toString().trimmed() : QString{};
    QStringList unavailable;
    if (available)
        for (const auto &item : response.value("incompatible").toArray())
            unavailable.append(item.toString());
    const auto warning = unavailable.isEmpty() ? QString{} :
        QStringLiteral("更新后暂不可用的插件\n%1").arg(unavailable.join("、"));
    detailUpdate.version->setText(available ? QStringLiteral("%1 → %2").arg(qApp->applicationVersion(), version)
                                             : QStringLiteral("当前版本 %1").arg(qApp->applicationVersion()));
    detailUpdate.check->setVisible(!available);
    for (auto *view : {&settingsUpdate, &detailUpdate})
    {
        view->notes->setText(notes);
        view->notesSection->setVisible(!notes.isEmpty());
        message(view->warning, warning);
        view->apply->setVisible(available);
    }
    if (!notes.isEmpty())
    {
        auto *scroll = detailUpdate.notesScroll;
        const int scrollbar = scroll->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, scroll);
        const int notesWidth = updatePopupWidth - 2 * (updatePopupInset + updateCardInset) - scrollbar;
        scroll->setFixedHeight(qBound(24, detailUpdate.notes->heightForWidth(notesWidth) + 4, 128));
    }
    if (!available)
    {
        setUpdateStatus("当前已是最新版本。");
        return;
    }
    const auto notice = response.value("message").toString();
    auto action = QStringLiteral("下载更新（%1）").arg(sizeLabel(response.value("download").toInteger()));
    if (ready)
        action = "重启并安装";
    else if (!response.value("installer").toString().isEmpty())
        action = "下载新版安装包";
    settingsUpdate.apply->setText(action);
    detailUpdate.apply->setText(action);
    if (ready)
        setUpdateStatus(QStringLiteral("版本 %1 已准备好，可以重启安装。").arg(version));
    else if (!notice.isEmpty())
        setUpdateStatus(QStringLiteral("可用版本 %1。%2").arg(version, notice));
    else
        setUpdateStatus(QStringLiteral("发现可用版本 %1。").arg(version));
}

void ReleasePage::updateAction(QWidget *owner)
{
    if (!settingsUpdate.check->isEnabled() || pendingUpdate.value("version").toString().isEmpty())
        return;
    const auto installer = pendingUpdate.value("installer").toString();
    if (!installer.isEmpty())
    {
        QDesktopServices::openUrl(QUrl(installer));
        return;
    }
    if (pendingUpdate.value("ready").toBool())
    {
        if (owner == updatePopup)
        {
            updatePopup->close();
            owner = window();
        }
        if (PanelStyle::confirm(owner, "安装更新", "现在重启简助手并安装更新？", "重启并安装") && !restart())
            setUpdateStatus("请完成当前截图、录制或关闭插件窗口后，再试一次。");
        return;
    }
    setUpdateBusy(true);
    setUpdateStatus("正在下载并校验更新…");
    run({"prepare"}, [this](const QJsonObject &response) {
        setUpdateBusy(false);
        if (response.value("ok").toBool())
            showUpdate(response);
        else
            setUpdateStatus(response.value("message").toString("下载更新失败，请重试。"));
    }, [this](const QJsonObject &progress) {
        const int value = qBound(0, qRound(progress.value("progress").toDouble() * 100), 100);
        for (auto *view : {&settingsUpdate, &detailUpdate})
        {
            view->progress->setValue(value);
            view->percent->setText(QStringLiteral("%1%").arg(value));
            view->spinner->hide();
            view->progressRow->show();
        }
    });
}

void ReleasePage::setUpdateStatus(const QString &text)
{
    auto *primary = updatePopup && updatePopup->isVisible() ? detailUpdate.status : settingsUpdate.status;
    for (auto *view : {&settingsUpdate, &detailUpdate})
    {
        if (!view->status || view->status->text() == text)
            continue;
        view->status->setText(text);
        if (view->status == primary && primary->isVisible())
        {
            QAccessibleEvent announcement(primary, QAccessible::Alert);
            QAccessible::updateAccessibility(&announcement);
        }
    }
}

void ReleasePage::message(QLabel *target, const QString &text)
{
    target->setText(text);
    target->setVisible(!text.isEmpty());
}

void ReleasePage::acknowledgeStartup()
{
    const auto path = qEnvironmentVariable("DESKTOOLS_READY_PATH");
    const auto token = qgetenv("DESKTOOLS_READY_TOKEN");
    if (path.isEmpty() || token.isEmpty())
        return;
    QSaveFile marker(path);
    if (marker.open(QIODevice::WriteOnly) && marker.write(token) == token.size())
        marker.commit();
}

bool ReleasePage::restartForUpdate()
{
    if (helper().isEmpty())
        return false;
    QProcess process;
    process.setProgram(helper());
    process.setArguments({"apply", QString::number(QCoreApplication::applicationPid())});
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    return process.startDetached();
}
