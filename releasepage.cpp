#include "releasepage.h"
#include "builtinplugins.h"
#include "panelstyle.h"
#include "screenshotocr.h"
#include <QAccessible>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QShortcut>
#include <algorithm>
#include <cmath>
#include <windows.h>

class PluginIconButton final : public QToolButton
{
  public:
    PluginIconButton(PanelStyle::Glyph glyph, bool installed)
        : art(PanelStyle::icon(glyph, installed, installed ? QColor{} : QColor("#42669e"))),
          mutedDark(installed ? QIcon{} : PanelStyle::icon(glyph, false, QColor("#b9d0f8"))),
          installed(installed)
    {
        setObjectName("pluginIcon");
        setFixedSize(PanelStyle::iconTileSize + 12, PanelStyle::iconTileSize + 12);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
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
    void showEvent(QShowEvent *event) override
    {
        QToolButton::showEvent(event);
        setActivity(busy, percent);
    }

    void hideEvent(QHideEvent *event) override
    {
        timer.stop();
        QToolButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QToolButton::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool dark = PanelStyle::darkTheme();
        const auto iconRect = rect().adjusted(6, 6, -6, -6);
        if (!busy && installed)
        {
            art.paint(&painter, iconRect);
            return;
        }

        QPainterPath tile;
        tile.addRoundedRect(PanelStyle::iconTileBounds.translated(iconRect.topLeft()),
                            PanelStyle::iconTileRadius, PanelStyle::iconTileRadius);
        if (busy)
        {
            paintWater(painter, tile, dark);
            return;
        }

        painter.fillPath(tile, dark ? QColor("#34435a") : QColor("#e9f0fc"));
        painter.strokePath(tile, QPen(dark ? QColor("#465a76") : QColor("#d4e1f5")));
        (dark ? mutedDark : art).paint(&painter, iconRect.adjusted(7, 7, -7, -7));
    }

  private:
    double targetLevel() const { return percent < 0 ? 0.13 : percent / 100.0; }

    void paintWater(QPainter &painter, const QPainterPath &tile, bool dark) const
    {
        const auto vessel = tile.boundingRect();
        const auto tint = palette().color(QPalette::Link);
        const auto water = dark ? QColor("#3a69bb") : QColor("#376bd5");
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
        glass.setColorAt(1, dark ? QColor("#263752") : QColor("#dcecff"));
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
        painter.strokePath(caption, QPen(QColor(24, 53, 108, 222), 1.7,
                                        Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.fillPath(caption, Qt::white);
        painter.restore();
        QColor rim = tint;
        rim.setAlpha(142);
        painter.strokePath(tile, QPen(rim));
    }

    const QIcon art, mutedDark;
    const bool installed;
    QTimer timer;
    int percent = -1;
    double phase = 0.0, level = 0.0;
    bool busy = false;
};

class PluginStateButton final : public QToolButton
{
  public:
    void setStatusGlyph(PanelStyle::Glyph value, bool emphasis)
    {
        glyph = value;
        colored = emphasis;
        updateIcon();
    }

  protected:
    void changeEvent(QEvent *event) override
    {
        QToolButton::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange)
            updateIcon();
    }

  private:
    void updateIcon()
    {
        const bool dark = PanelStyle::darkTheme();
        const QColor ink = colored ? QColor(dark ? "#a2c1ff" : "#285cb3") :
                                     QColor(dark ? "#bccee8" : "#506984");
        setIcon(PanelStyle::icon(glyph, false, ink));
    }

    PanelStyle::Glyph glyph = PanelStyle::Glyph::Download;
    bool colored = false;
};

namespace
{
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

PanelStyle::Glyph pluginGlyph(const QString &id)
{
    using PanelStyle::Glyph;
    if (id == screenshotOcrId)
        return Glyph::TextScan;
    return id == "file-search" ? Glyph::Search : id == "batch-rename" ? Glyph::Rename : Glyph::Toolbox;
}

QString sizeLabel(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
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

ReleasePage::ReleasePage(QSettings &settings, std::function<bool()> restart,
                         std::function<void(const QString &)> notify, std::function<void()> startScreenshot,
                         QWidget *parent)
    : QWidget(parent), settings(settings), restart(std::move(restart)), notify(std::move(notify)),
      startScreenshot(std::move(startScreenshot))
{
    const auto shadow = PanelStyle::cardShadowMargins;
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    catalogView = new QWidget;
    root->addWidget(catalogView);
    auto *layout = new QVBoxLayout(catalogView);
    layout->setContentsMargins(20 - shadow.left(), 6, 20 - shadow.right(), 14 - shadow.bottom());
    layout->setSpacing(10);
    auto *controls = new QVBoxLayout;
    controls->setContentsMargins(shadow.left(), 0, shadow.right(), 0);
    controls->setSpacing(10);
    layout->addLayout(controls);

    auto *heading = new QHBoxLayout;
    heading->addWidget(label("插件中心", "featureName"), 1);
    catalogSpinner = PanelStyle::activityIndicator();
    catalogSpinner->hide();
    heading->addWidget(catalogSpinner);
    reload = actionButton("刷新目录");
    heading->addWidget(reload);
    controls->addLayout(heading);

    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);
    filter = PanelStyle::sectionTabs();
    filter->setAccessibleName("筛选插件");
    filter->addTab("全部插件");
    filter->addTab("已安装");
    toolbar->addWidget(filter, 1);
    search = new QLineEdit;
    search->setProperty("searchField", true);
    search->setPlaceholderText("搜索名称、分类或描述");
    search->setAccessibleName("搜索插件");
    search->setClearButtonEnabled(true);
    toolbar->addWidget(search, 1);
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
    pluginBody = new QWidget;
    auto *results = new QVBoxLayout(pluginBody);
    results->setContentsMargins(shadow);
    results->setSpacing(0);
    pluginGrid = new QGridLayout;
    pluginGrid->setSpacing(18);
    results->addLayout(pluginGrid);
    emptyState = PanelStyle::surfaceCard();
    auto *empty = new QVBoxLayout(emptyState);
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
    detail->setContentsMargins(18, 14, 18, 16);
    detail->setSpacing(12);
    auto *bar = new QHBoxLayout;
    bar->addWidget(label("插件详情", "section"), 1);
    drawerClose = new QToolButton;
    drawerClose->setObjectName("pluginIcon");
    drawerClose->setIcon(PanelStyle::icon(PanelStyle::Glyph::Close));
    drawerClose->setIconSize({18, 18});
    drawerClose->setFixedSize(36, 36);
    drawerClose->setAccessibleName("关闭插件详情");
    drawerClose->setToolTip("关闭插件详情");
    bar->addWidget(drawerClose);
    detail->addLayout(bar);
    auto *identity = new QHBoxLayout;
    identity->setSpacing(12);
    drawerIcon = new QLabel;
    identity->addWidget(drawerIcon);
    drawerName = label({}, "featureName");
    identity->addWidget(drawerName, 1);
    detail->addLayout(identity);
    drawerVersion = label({}, "muted");
    detail->addWidget(drawerVersion);
    auto *detailScroll = new QScrollArea;
    detailScroll->setWidgetResizable(true);
    detailScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *detailBody = new QWidget;
    auto *copy = new QVBoxLayout(detailBody);
    copy->setContentsMargins(0, 4, 4, 4);
    copy->setSpacing(9);
    copy->addWidget(label("插件说明", "section"));
    drawerDescription = label({});
    copy->addWidget(drawerDescription);
    copy->addSpacing(8);
    drawerNotesHeading = label("版本说明", "section");
    copy->addWidget(drawerNotesHeading);
    drawerNotes = label({}, "muted");
    copy->addWidget(drawerNotes);
    copy->addStretch();
    detailScroll->setWidget(detailBody);
    detailBody->setAutoFillBackground(false);
    detailScroll->viewport()->setAutoFillBackground(false);
    detail->addWidget(detailScroll, 1);
    auto *detailActions = new QHBoxLayout;
    drawerAction = actionButton({}, true);
    drawerRemove = actionButton("卸载插件");
    drawerRemove->setProperty("destructive", true);
    detailActions->addWidget(drawerAction);
    detailActions->addStretch();
    detailActions->addWidget(drawerRemove);
    detail->addLayout(detailActions);
    drawerMotion = new QPropertyAnimation(drawer, "geometry", this);
    drawerMotion->setDuration(190);
    drawerMotion->setEasingCurve(QEasingCurve::OutCubic);
    connect(drawerMotion, &QPropertyAnimation::finished, this, [this] {
        if (!drawerOpen)
        {
            drawerLayer->hide();
            catalogView->setEnabled(true);
            if (previousDrawerFocus && previousDrawerFocus->isEnabled())
                previousDrawerFocus->setFocus();
            else
                search->setFocus();
        }
    });
    connect(drawerClose, &QToolButton::clicked, this, &ReleasePage::closePluginDetails);
    auto *dismiss = new QShortcut(QKeySequence(Qt::Key_Escape), drawer);
    dismiss->setContext(Qt::WidgetWithChildrenShortcut);
    connect(dismiss, &QShortcut::activated, this, &ReleasePage::closePluginDetails);
    connect(drawerAction, &QPushButton::clicked, this, [this] {
        const auto id = drawerPlugin.value("id").toString();
        const auto version = drawerPlugin.value("available").toString();
        closePluginDetails();
        if (version.isEmpty())
            pluginAction("plugin-open", id);
        else
            pluginAction("plugin-install", id, {version});
    });
    connect(drawerRemove, &QPushButton::clicked, this, [this] {
        confirmUninstall(drawerPlugin.value("id").toString(), drawerPlugin.value("name").toString());
    });

    const auto changeView = [this] { renderPlugins(true); };
    connect(filter, &QTabBar::currentChanged, this, changeView);
    connect(search, &QLineEdit::textChanged, this, changeView);
    connect(reload, &QPushButton::clicked, this, &ReleasePage::refresh);
    connect(emptyAction, &QPushButton::clicked, this, [this] {
        if (!search->text().trimmed().isEmpty())
        {
            search->clear();
            search->setFocus();
        }
        else if (filter->currentIndex() == 1)
        {
            filter->setCurrentIndex(0);
            filter->setFocus();
        }
        else
            refresh();
    });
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
    if (pluginProcess || !activePlugin.isEmpty() || helper().isEmpty())
        return;
    catalogLoading = true;
    message(catalogStatus, {});
    pluginProcess = run({"plugins", qApp->applicationVersion(), "online"}, [this](const QJsonObject &response) {
        catalogLoading = false;
        hasCatalog = true;
        const bool ok = response.value("ok").toBool();
        const auto text = response.value("message").toString();
        catalogUnavailable = !ok || !text.isEmpty();
        if (ok)
        {
            plugins = response.value("plugins").toArray();
            ocrInstalled = pluginRow(plugins, screenshotOcrId).value("canOpen").toBool();
        }
        message(catalogStatus, text);
        renderPlugins();
    });
    renderPlugins();
}

void ReleasePage::renderPlugins(bool resetScroll)
{
    const int scrollPosition = pluginScroll->verticalScrollBar()->value();
    cardControls.clear();
    while (auto *item = pluginGrid->takeAt(0))
    {
        delete item->widget();
        delete item;
    }
    pluginCards.clear();
    pluginColumns = 0;
    const QString query = search->text().simplified();
    const QStringList terms = query.split(' ', Qt::SkipEmptyParts);
    const bool installedOnly = filter->currentIndex() == 1;
    int installedCount = 0;
    auto addVisibleCard = [&](const QJsonObject &plugin) {
        QStringList fields;
        for (const auto *field : {"name", "category", "description", "id"})
            fields.append(plugin.value(field).toString());
        const auto searchable = fields.join(' ');
        if (std::all_of(terms.begin(), terms.end(), [&searchable](const QString &term) {
                return searchable.contains(term, Qt::CaseInsensitive);
            }))
            pluginCards.append(makePluginCard(plugin));
    };
    for (const auto &item : plugins)
    {
        const auto plugin = item.toObject();
        const bool installed = !plugin.value("installed").toString().isEmpty();
        if (installed)
            ++installedCount;
        if (installedOnly && !installed)
            continue;
        addVisibleCard(plugin);
    }
    filter->setTabText(0, QString("全部插件  %1").arg(plugins.size()));
    filter->setTabText(1, QString("已安装  %1").arg(installedCount));
    pluginCount->setText(QString("找到 %1 个插件").arg(pluginCards.size()));
    pluginCount->setVisible(hasCatalog && !query.isEmpty());
    emptyState->setVisible(pluginCards.isEmpty());
    QString title, detail, action;
    if (helper().isEmpty())
    {
        title = "插件目录不可用";
        detail = "请使用带插件中心的测试版或安装版。";
    }
    else if (catalogLoading)
    {
        title = "正在加载插件";
        detail = "正在读取本机插件并连接插件目录。";
    }
    else if (!query.isEmpty())
    {
        title = "没有找到匹配的插件";
        detail = "试试更短的名称或其他关键词。";
        action = "清除搜索";
    }
    else if (installedOnly)
    {
        title = "还没有安装插件";
        detail = "可以在全部插件中选择要添加的工具。";
        action = "查看全部插件";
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
    arrangePluginCards();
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

QWidget *ReleasePage::makePluginCard(const QJsonObject &plugin)
{
    const auto name = plugin.value("name").toString();
    const auto id = plugin.value("id").toString();
    const bool installed = !plugin.value("installed").toString().isEmpty();
    const bool canOpen = plugin.value("canOpen").toBool();
    const bool hasUpdate = installed && !plugin.value("available").toString().isEmpty();
    auto *card = PanelStyle::surfaceCard();
    card->setParent(pluginBody);
    card->setObjectName("pluginTile");
    card->setProperty("installed", installed);
    auto *layers = new QGridLayout(card);
    layers->setContentsMargins(0, 0, 0, 0);
    auto *content = new QHBoxLayout;
    content->setContentsMargins(9, 11, 9, 10);
    content->setSpacing(10);
    CardControls controls;
    controls.name = name;
    controls.canOpen = canOpen;
    controls.details = actionButton({});
    controls.details->setObjectName("pluginCardTarget");
    controls.details->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    controls.details->setAccessibleName("插件详情 " + name);
    layers->addWidget(controls.details, 0, 0);
    connect(controls.details, &QPushButton::clicked, this, [this, plugin] { showPluginDetails(plugin); });

    controls.icon = new PluginIconButton(pluginGlyph(id), installed);
    controls.icon->setAccessibleName((canOpen ? "打开 " : "查看详情 ") + name);
    controls.icon->setToolTip(controls.icon->accessibleName());
    content->addWidget(controls.icon, 0, Qt::AlignVCenter);
    auto *identity = new QVBoxLayout;
    identity->setSpacing(3);
    auto *title = label(name, "cardName");
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    title->setAttribute(Qt::WA_TransparentForMouseEvents);
    identity->addWidget(title);
    auto *category = label(plugin.value("category").toString(), "muted");
    category->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    category->setAttribute(Qt::WA_TransparentForMouseEvents);
    identity->addWidget(category);
    controls.text = label({}, "pluginActivityText");
    controls.text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    controls.text->setAttribute(Qt::WA_TransparentForMouseEvents);
    identity->addWidget(controls.text);
    content->addLayout(identity, 1);
    controls.idleBadge = hasUpdate ? (plugin.value("rollback").toBool() ? "可回退" : "有更新") :
                         installed ? "已下载" : "未下载";
    controls.badge = new PluginStateButton;
    controls.badge->setObjectName("pluginStateControl");
    controls.badge->setCursor(Qt::PointingHandCursor);
    controls.badge->setFocusPolicy(Qt::StrongFocus);
    controls.badge->setFixedSize(34, 34);
    controls.badge->setIconSize({20, 20});
    content->addWidget(controls.badge, 0, Qt::AlignVCenter);
    layers->addLayout(content, 0, 0);
    controls.details->lower();

    connect(controls.badge, &QToolButton::clicked, this, [this, id, plugin] {
        if (activePlugin == id && pluginProcess && activityByPlugin.value(id).cancel)
        {
            pluginProcess->write("cancel\n");
            showPluginActivity(id, {"正在取消下载…", true, false, activityByPlugin.value(id).percent});
            return;
        }
        showPluginDetails(plugin);
    });
    connect(controls.icon, &QToolButton::clicked, this, [this, canOpen, id, plugin] {
        if (canOpen)
            pluginAction("plugin-open", id);
        else
            showPluginDetails(plugin);
    });
    cardControls.insert(id, controls);
    return card;
}

QRect ReleasePage::drawerBounds(bool open) const
{
    const QRect area = drawerLayer->rect();
    const int extent = qMin(338, qMax(0, area.width() - 18));
    return QRect(open ? area.width() - extent : area.width(), 0, extent, area.height());
}

void ReleasePage::showPluginDetails(const QJsonObject &plugin)
{
    if (catalogLoading)
        return;
    drawerPlugin = plugin;
    const auto id = plugin.value("id").toString();
    const auto installed = plugin.value("installed").toString();
    const auto available = plugin.value("available").toString();
    const auto required = plugin.value("required").toString();
    const bool canOpen = plugin.value("canOpen").toBool();
    const bool rollback = plugin.value("rollback").toBool();

    drawerIcon->setPixmap(PanelStyle::icon(pluginGlyph(id), true).pixmap(QSize(52, 52), devicePixelRatioF()));
    drawerClose->setIcon(PanelStyle::icon(PanelStyle::Glyph::Close, false,
                             PanelStyle::darkTheme() ? QColor("#d1d1d1") : QColor("#535d69")));
    drawerName->setText(plugin.value("name").toString());
    drawerDescription->setText(plugin.value("description").toString());
    QStringList version;
    if (!installed.isEmpty())
        version << "当前版本 " + installed;
    if (!available.isEmpty())
        version << (installed.isEmpty() ? "可用版本 " : rollback ? "可回退至 " : "可更新至 ") + available
                << sizeLabel(plugin.value("size").toInteger());
    if (!required.isEmpty())
        version << "适用主程序 " + required;
    message(drawerVersion, version.join("  ·  "));
    const auto notes = plugin.value("notes").toString().trimmed();
    drawerNotesHeading->setText(installed.isEmpty() ? "版本说明" : "新版本说明");
    drawerNotesHeading->setVisible(!available.isEmpty());
    message(drawerNotes, available.isEmpty() ? QString{} :
                         notes.isEmpty() ? "暂无版本说明。" : notes);
    drawerAction->setVisible(!available.isEmpty() || canOpen);
    drawerAction->setText(available.isEmpty() ? (id == screenshotOcrId ? "开始截图" : "打开插件") :
                          installed.isEmpty() ? "下载安装" :
                          rollback ? "回退版本" : "更新插件");
    drawerRemove->setVisible(!installed.isEmpty());
    drawerAction->setEnabled(activePlugin.isEmpty());
    drawerRemove->setEnabled(activePlugin.isEmpty());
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
    {
        drawerLayer->hide();
        catalogView->setEnabled(true);
        if (previousDrawerFocus && previousDrawerFocus->isEnabled())
            previousDrawerFocus->setFocus();
        else
            search->setFocus();
    }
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
    {
        closePluginDetails();
        pluginAction("plugin-uninstall", id, {clear->isChecked() ? "remove" : "keep"});
    }
}

void ReleasePage::arrangePluginCards()
{
    // Keep the column count stable as the vertical scrollbar appears or disappears.
    const int columns = qBound(1, (pluginScroll->width() - 16) / 223, 4);
    if (pluginColumns == columns)
        return;
    pluginColumns = columns;
    while (auto *item = pluginGrid->takeAt(0))
        delete item;
    for (int column = 0; column < 4; ++column)
        pluginGrid->setColumnStretch(column, column < columns ? 1 : 0);
    for (int index = 0; index < pluginCards.size(); ++index)
        pluginGrid->addWidget(pluginCards[index], index / columns, index % columns, Qt::AlignTop);
}

bool ReleasePage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == pluginScroll->viewport() && event->type() == QEvent::Resize && pluginGrid)
        arrangePluginCards();
    return QWidget::eventFilter(watched, event);
}

void ReleasePage::showPluginActivity(const QString &id, Activity activity)
{
    const bool changed = activityByPlugin.value(id).text != activity.text;
    activityByPlugin.insert(id, std::move(activity));
    updatePluginCard(id);
    if (changed && cardControls.contains(id) && !activityByPlugin.value(id).text.isEmpty())
    {
        QAccessibleEvent update(cardControls.value(id).text, QAccessible::Alert);
        QAccessible::updateAccessibility(&update);
    }
}

void ReleasePage::updatePluginControls()
{
    const bool busy = catalogLoading || !activePlugin.isEmpty();
    reload->setEnabled(!busy && !helper().isEmpty());
    reload->setText(catalogLoading && hasCatalog ? "正在刷新…" : "刷新目录");
    catalogSpinner->setVisible(catalogLoading && hasCatalog && !pluginCards.isEmpty());
    initialSpinner->setVisible(catalogLoading && pluginCards.isEmpty());
    emptyAction->setEnabled(!catalogLoading);
    drawerAction->setEnabled(!busy);
    drawerRemove->setEnabled(!busy);
    for (auto it = cardControls.cbegin(); it != cardControls.cend(); ++it)
        updatePluginCard(it.key());
}

void ReleasePage::updatePluginCard(const QString &id)
{
    const auto it = cardControls.constFind(id);
    if (it == cardControls.cend())
        return;
    const auto activity = activityByPlugin.value(id);
    it->details->setEnabled(!catalogLoading);
    it->icon->setEnabled(!catalogLoading && (!it->canOpen || activePlugin.isEmpty()));
    it->badge->setEnabled(!catalogLoading);
    using PanelStyle::Glyph;
    const auto label = activity.cancel ? QString("取消下载") : it->idleBadge;
    const auto intent = activity.cancel ? "取消下载 " + it->name : "查看 " + it->name + " 详情";
    if (it->badge->accessibleDescription() != label)
    {
        const bool publishedUpdate = label == "有更新" || label == "可回退";
        const bool actionable = publishedUpdate || activity.cancel;
        const auto glyph = activity.cancel ? Glyph::Close : publishedUpdate ? Glyph::Refresh :
                           label == "已下载" ? Glyph::Check : Glyph::Download;
        it->badge->setStatusGlyph(glyph, actionable || label == "已下载");
        it->badge->setAccessibleDescription(label);
        it->badge->setAccessibleName(intent);
        it->badge->setToolTip(activity.cancel ? label : label + " · " + intent);
        it->badge->setProperty("accented", actionable);
        it->badge->style()->unpolish(it->badge);
        it->badge->style()->polish(it->badge);
        it->badge->update();
    }
    it->text->setText(activity.text);
    it->text->setVisible(!activity.text.isEmpty());
    it->details->setToolTip(activity.text.isEmpty() ? it->details->accessibleName() : activity.text);
    it->icon->setAccessibleDescription(activity.percent < 0 ? activity.text :
                                       activity.text + " " + QString::number(activity.percent) + '%');
    it->icon->setActivity(activity.busy, activity.percent);
}

void ReleasePage::pluginAction(const QString &command, const QString &id, const QStringList &extra)
{
    if (pluginProcess || !activePlugin.isEmpty())
        return;
    if (id == screenshotOcrId && command == "plugin-open")
    {
        startScreenshot();
        return;
    }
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
        const auto refreshed = pluginRow(latest, id);
        if (response.value("ok").toBool() && response.value("message").toString().isEmpty())
            plugins = latest;
        else
        {
            // Keep the existing online catalog if refreshing it failed after changing local state.
            for (qsizetype i = 0; i < plugins.size(); ++i)
                if (plugins.at(i).toObject().value("id").toString() == id)
                {
                    plugins.replace(i, refreshed.isEmpty() ? fallback : refreshed);
                    break;
                }
        }
        activePlugin.clear();
        if (uninstall)
            showPluginActivity(id, {});
        else
            showPluginActivity(id, {rollback ? "回退完成" : updating ? "更新完成" : "安装完成"});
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
        process->setArguments({"--builtin-plugin", id, theme, "--data-dir", response.value("dataDir").toString()});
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

void ReleasePage::addUpdateSettings(QVBoxLayout *layout)
{
    auto *card = PanelStyle::surfaceCard();
    auto *content = new QVBoxLayout(card);
    content->setContentsMargins(18, 12, 18, 12);
    content->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    auto *icon = new QLabel;
    icon->setPixmap(PanelStyle::icon(PanelStyle::Glyph::Refresh, true).pixmap(QSize(40, 40), card->devicePixelRatioF()));
    header->addWidget(icon);
    auto *version = new QVBoxLayout;
    version->setSpacing(2);
    version->addWidget(label("版本更新", "section"));
    version->addWidget(label("当前版本 " + qApp->applicationVersion(), "muted"));
    header->addLayout(version, 1);
    checkButton = actionButton("检查更新");
    checkButton->setObjectName("updateCheck");
    applyButton = actionButton("下载更新", true);
    for (auto *button : {checkButton, applyButton})
    {
        button->setProperty("updateAction", true);
        header->addWidget(button);
    }
    applyButton->hide();
    content->addLayout(header);

    auto *statusPanel = new QFrame;
    statusPanel->setObjectName("updateStatusPanel");
    auto *statusLayout = new QVBoxLayout(statusPanel);
    statusLayout->setContentsMargins(12, 8, 12, 8);
    statusLayout->setSpacing(6);
    auto *feedback = new QHBoxLayout;
    feedback->setSpacing(6);
    updateSpinner = PanelStyle::activityIndicator();
    updateSpinner->hide();
    updateStatus = label({}, "updateStatus");
    feedback->addWidget(updateSpinner);
    feedback->addWidget(updateStatus, 1);
    statusLayout->addLayout(feedback);

    updateProgressRow = new QWidget;
    auto *progress = new QHBoxLayout(updateProgressRow);
    progress->setContentsMargins(0, 0, 0, 0);
    progress->setSpacing(8);
    updateProgress = new QProgressBar;
    updateProgress->setObjectName("updateProgress");
    updateProgress->setAccessibleName("更新下载进度");
    updateProgress->setTextVisible(false);
    updateProgress->setFixedHeight(6);
    updatePercent = label({}, "updatePercent");
    updatePercent->setWordWrap(false);
    updatePercent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    updatePercent->setMinimumWidth(updatePercent->fontMetrics().horizontalAdvance("100%"));
    progress->addWidget(updateProgress, 1);
    progress->addWidget(updatePercent);
    statusLayout->addWidget(updateProgressRow);
    updateProgressRow->hide();
    content->addWidget(statusPanel);

    updateNotesSection = new QWidget;
    auto *notes = new QVBoxLayout(updateNotesSection);
    notes->setContentsMargins(0, 0, 0, 0);
    notes->setSpacing(4);
    notes->addWidget(label("更新说明", "section"));
    updateNotes = label({}, "muted");
    notes->addWidget(updateNotes);
    content->addWidget(updateNotesSection);
    updateNotesSection->hide();
    updateWarning = label({}, "updateWarning");
    content->addWidget(updateWarning);
    updateWarning->hide();

    layout->addWidget(card);
    connect(checkButton, &QPushButton::clicked, this, [this] { checkUpdate(); });
    connect(applyButton, &QPushButton::clicked, this, [this] { updateAction(); });
    if (!qEnvironmentVariableIsSet("DESKTOOLS_INSTALLED") || helper().isEmpty())
    {
        checkButton->setEnabled(false);
        setUpdateStatus("安装版支持在线更新。");
        return;
    }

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
    QTimer::singleShot(4500, this, [this] {
        if (settings.value("updates/automatic", true).toBool() &&
            settings.value("updates/lastCheck").toDate() != QDate::currentDate())
            checkUpdate(true);
    });
}

void ReleasePage::checkUpdate(bool automatic)
{
    if (!checkButton->isEnabled())
        return;
    checkButton->setEnabled(false);
    applyButton->setEnabled(false);
    updateSpinner->show();
    setUpdateStatus("正在检查更新…");
    run({"check"}, [this, automatic](const QJsonObject &response) {
        updateSpinner->hide();
        checkButton->setEnabled(true);
        applyButton->setEnabled(true);
        if (!response.value("ok").toBool())
        {
            setUpdateStatus(response.value("message").toString("检查更新失败，请重试。"));
            return;
        }
        settings.setValue("updates/lastCheck", QDate::currentDate());
        showUpdate(response);
        if (automatic && !response.value("version").toString().isEmpty())
            notify("简助手有新版本，可在「设置 → 版本更新」中查看。");
    });
}

void ReleasePage::showUpdate(const QJsonObject &response)
{
    pendingUpdate = response;
    const auto version = response.value("version").toString();
    const bool available = !version.isEmpty();
    const auto notes = available ? response.value("notes").toString().trimmed() : QString{};
    updateNotes->setText(notes);
    updateNotesSection->setVisible(!notes.isEmpty());
    QStringList unavailable;
    if (available)
        for (const auto &item : response.value("incompatible").toArray())
            unavailable.append(item.toString());
    message(updateWarning, unavailable.isEmpty() ? QString{} :
            QStringLiteral("更新后暂不可用的插件\n%1").arg(unavailable.join("、")));
    applyButton->setVisible(available);
    if (!available)
    {
        setUpdateStatus("当前已是最新版本。");
        return;
    }
    const auto notice = response.value("message").toString();
    if (!response.value("installer").toString().isEmpty())
        applyButton->setText("下载新版安装包");
    else if (response.value("ready").toBool())
        applyButton->setText("重启并安装");
    else
        applyButton->setText("下载更新（" + sizeLabel(response.value("download").toInteger()) + "）");
    if (response.value("ready").toBool())
        setUpdateStatus(QStringLiteral("版本 %1 已准备好，可以重启安装。").arg(version));
    else if (!notice.isEmpty())
        setUpdateStatus(QStringLiteral("可用版本 %1。%2").arg(version, notice));
    else
        setUpdateStatus(QStringLiteral("发现可用版本 %1。").arg(version));
}

void ReleasePage::updateAction()
{
    const auto installer = pendingUpdate.value("installer").toString();
    if (!installer.isEmpty())
    {
        QDesktopServices::openUrl(QUrl(installer));
        return;
    }
    if (pendingUpdate.value("ready").toBool())
    {
        if (PanelStyle::confirm(applyButton->window(), "安装更新", "现在重启简助手并安装更新？", "重启并安装") && !restart())
            setUpdateStatus("请完成当前截图、录制或关闭插件窗口后，再试一次。");
        return;
    }
    checkButton->setEnabled(false);
    applyButton->setEnabled(false);
    updateSpinner->show();
    setUpdateStatus("正在下载并校验更新…");
    run({"prepare"}, [this](const QJsonObject &response) {
        updateProgressRow->hide();
        updateSpinner->hide();
        checkButton->setEnabled(true);
        applyButton->setEnabled(true);
        if (response.value("ok").toBool())
            showUpdate(response);
        else
            setUpdateStatus(response.value("message").toString("下载更新失败，请重试。"));
    }, [this](const QJsonObject &progress) {
        const int value = qBound(0, qRound(progress.value("progress").toDouble() * 100), 100);
        updateProgress->setValue(value);
        updatePercent->setText(QStringLiteral("%1%").arg(value));
        updateSpinner->hide();
        updateProgressRow->show();
    });
}

void ReleasePage::setUpdateStatus(const QString &text)
{
    if (updateStatus->text() == text)
        return;
    updateStatus->setText(text);
    if (updateStatus->isVisible())
    {
        QAccessibleEvent announcement(updateStatus, QAccessible::Alert);
        QAccessible::updateAccessibility(&announcement);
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
