#include "monitoreditor.h"
#include "ui/actionscene.h"
#include "ui/panelstyle.h"

namespace Monitor
{
namespace
{
using PanelStyle::Glyph;

QLabel *label(const QString &text, const char *role = "")
{
    auto *l = new QLabel(text);
    l->setObjectName(role);
    l->setTextFormat(Qt::PlainText);
    return l;
}

QPushButton *button(const QString &name)
{
    auto *b = new QPushButton(name);
    b->setAutoDefault(false);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QVBoxLayout *scrollBody(QBoxLayout &layout)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto *body = new QWidget;
    scroll->setWidget(body);
    body->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    layout.addWidget(scroll, 1);
    auto *box = new QVBoxLayout(body);
    box->setSpacing(10);
    box->setContentsMargins(0, 0, 9, 0);
    box->setAlignment(Qt::AlignTop);
    return box;
}

class Preview final : public QWidget
{
    const View &view;
    const Options &options;
    const int &style;
    QPixmap frosted;
    qint64 sourceKey = 0;

  public:
    Preview(const View &v, const Options &o, const int &mode) : view(v), options(o), style(mode)
    {
        setAccessibleName("桌面监控实时预览");
        setMinimumHeight(142);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath path;
        path.addRoundedRect(rect(), 12, 12);
        p.setClipPath(path);
        const auto image = PanelStyle::landscape(PanelStyle::darkTheme(), QSizeF(size()) * devicePixelRatioF());
        auto size = image.size().scaled(this->size(), Qt::KeepAspectRatioByExpanding);
        const QRect landscape((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(),
                              size.height());
        p.drawPixmap(landscape, image);
        const QSize actual = view.extent(options, style);
        double factor =
            qMin(options.scale / 100., qMin((width() - 24.) / actual.width(), (height() - 22.) / actual.height()));
        QTransform transform;
        transform.translate((width() - actual.width() * factor) * .5, (height() - actual.height() * factor) * .5);
        transform.scale(factor, factor);
        p.setOpacity(options.opacity / 100.);
        if (options.blur)
        {
            // Approximate the Windows backdrop in the example landscape, behind the text and charts only.
            if (sourceKey != image.cacheKey())
            {
                sourceKey = image.cacheKey();
                frosted = image.scaledToWidth(42, Qt::SmoothTransformation);
            }
            p.save();
            p.setClipPath(transform.map(view.silhouette(options, style)), Qt::IntersectClip);
            p.drawPixmap(landscape, frosted);
            p.restore();
        }
        p.setTransform(transform, true);
        view.paint(p, options, style);
    }
};

class ColorButton final : public QPushButton
{
  public:
    QColor shade;
    explicit ColorButton(const QString &name)
    {
        setAutoDefault(false);
        setFixedSize(30, 30);
        setAccessibleName(name);
        setToolTip(name);
        setCursor(Qt::PointingHandCursor);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto &t = PanelStyle::tokens();
        p.setPen(QPen(hasFocus() || underMouse() ? t.link : t.divider, 1.5));
        p.setBrush(t.surface);
        p.drawEllipse(QPointF(15, 15), 11.5, 11.5);
        p.setPen(Qt::NoPen);
        p.setBrush(shade);
        p.drawEllipse(QPointF(15, 15), 8, 8);
    }
};

class StyleSample final : public QPushButton
{
    const View &view;
    const Options &source;
    int style;

  public:
    StyleSample(const View &v, const Options &o, int mode) : view(v), source(o), style(mode)
    {
        setAccessibleName(styleNames.at(mode));
        setAutoDefault(false);
        setCheckable(true);
        setMinimumSize(94, 106);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::PointingHandCursor);
    }
    void paintEvent(QPaintEvent *) override
    {
        const auto &t = PanelStyle::tokens();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool active = isChecked() || hasFocus();
        p.setPen(QPen(active ? t.link : t.divider, active ? 1.6 : 1.));
        p.setBrush(isChecked() ? t.midlight : underMouse() ? t.controlHover : t.control);
        p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 11, 11);
        p.setPen(isChecked() ? t.link : t.text);
        auto f = font();
        f.setPixelSize(13);
        f.setWeight(isChecked() ? QFont::DemiBold : QFont::Normal);
        p.setFont(f);
        p.drawText(QRect(0, height() - 34, width(), 24), Qt::AlignCenter, styleNames.at(style));
        Options sample = source;
        const int limit = style == Dial ? 1 : style == Layers || style == Orbit || style == Segments ? 3 : 2;
        sample.items = source.items.mid(0, limit);
        const auto size = view.extent(sample, style);
        const double factor = qMin((width() - 20.) / size.width(), (height() - 51.) / size.height());
        p.translate((width() - size.width() * factor) / 2., (height() - 24 - size.height() * factor) / 2.);
        p.scale(factor, factor);
        view.paint(p, sample, style);
    }
};

class TileDelegate final : public QStyledItemDelegate
{
  public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        p->save();
        const auto &t = PanelStyle::tokens();
        const bool active = option.state.testFlag(QStyle::State_Selected);
        auto r = option.rect.adjusted(0, 1, 0, -1);
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(active                                           ? t.midlight
                    : option.state.testFlag(QStyle::State_MouseOver) ? t.control
                                                                     : QColor(Qt::transparent));
        p->drawRoundedRect(r, 9, 9);
        p->setBrush(t.placeholder);
        for (int y : {-5, 0, 5})
            for (int x : {10, 14})
                p->drawEllipse(QPointF(r.left() + x, r.center().y() + y), 1.15, 1.15);
        p->setBrush(index.data(Qt::UserRole + 2).value<QColor>());
        p->drawEllipse(QPoint(r.right() - 13, r.center().y()), 4, 4);
        auto font = option.font;
        font.setPixelSize(14);
        font.setWeight(QFont::DemiBold);
        p->setPen(active ? t.link : t.text);
        p->setFont(font);
        p->drawText(r.adjusted(26, 4, -23, -24), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, r.width() - 49));
        font.setWeight(QFont::Normal);
        font.setPixelSize(12);
        p->setFont(font);
        p->setPen(t.placeholder);
        p->drawText(r.adjusted(26, 26, -18, -4), Qt::AlignVCenter, index.data(Qt::UserRole + 1).toString());
        p->restore();
    }
};

class Editor final : public QDialog
{
    const View &view;
    View previewData;
    Layout &layoutState;
    Profiles &profiles;
    std::function<void(bool)> applyLive;
    Options o;
    int style;
    Preview *preview;
    QLabel *count, *dimensions, *hint;
    QComboBox *styleBox;
    QTabBar *tabs;
    QStackedLayout *pages;
    QTimer timer;
    std::array<QPushButton *, Count> metrics{};
    std::array<QLabel *, Count> readings{};
    std::array<ColorButton *, Count> swatches{};
    std::array<ColorButton *, 4> global{};
    QList<QPushButton *> palettes;
    QList<StyleSample *> samples;
    QList<std::function<void()>> sync;
    QList<std::function<void()>> updateHardware;

    QListWidget *widgets;
    QComboBox *screens;
    QPushButton *removeWidget, *loadProfile, *removeProfile;
    QCheckBox *shown;
    QPushButton *vertical, *horizontal;
    QTabBar *order;
    QComboBox *plans;
    bool live = true, ready = false;
    QString lastDisplay;

    void populateScreens()
    {
        QSignalBlocker block(screens);
        screens->clear();
        int n = 0;
        for (auto *s : QGuiApplication::screens())
        {
            const auto size = s->size();
            screens->addItem(QString("屏幕 %1  ·  %2 × %3").arg(++n).arg(size.width()).arg(size.height()),
                             screenKey(s));
            screens->setItemData(n - 1, s->name() + "  " + s->model(), Qt::ToolTipRole);
        }
        lastDisplay = layoutState.active().screen;
        const bool connected = screens->findData(lastDisplay) >= 0;
        horizontal->setEnabled(connected);
        vertical->setEnabled(connected);
        if (!connected)
            screens->addItem("已断开 · 暂用主屏", lastDisplay);
        screens->setCurrentIndex(screens->findData(lastDisplay));
    }

    void selectWidget()
    {
        const auto &w = layoutState.active();
        o = w.options;
        style = w.style;
        QSignalBlocker guard(shown);
        shown->setChecked(w.visible);
        populateScreens();
        syncOptions();
    }

    void updateList()
    {
        QSignalBlocker guard(widgets);
        widgets->clear();
        for (auto &w : std::as_const(layoutState.widgets))
        {
            auto *item = new QListWidgetItem(w.name, widgets);
            item->setData(Qt::UserRole, w.id);
            item->setSizeHint({0, 54});
            item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
        }
        removeWidget->setEnabled(widgets->count() > 1);
        widgets->setCurrentRow(layoutState.current);
        selectWidget();
    }

    void updateRows()
    {
        QSignalBlocker guard(widgets);
        for (int i = 0; i < widgets->count(); ++i)
        {
            auto *item = widgets->item(i);
            auto &w = layoutState.widgets.at(i);
            const int screenIndex = QGuiApplication::screens().indexOf(findScreen(w.screen));
            QString location = screenIndex < 0 ? "离线" : QString("屏幕 %1").arg(screenIndex + 1);
            item->setData(Qt::UserRole + 1,
                          w.visible ? styleNames[w.style] + "  ·  " + location : QStringLiteral("已隐藏"));
            item->setData(Qt::UserRole + 2, w.visible ? colors(w.options).inks[w.options.items.first()]
                                                      : PanelStyle::tokens().placeholder);
            item->setToolTip(w.name + "  ·  " + view.summary(w.options));
        }
    }

    void refreshPlans(const QString &key = {})
    {
        plans->clear();
        if (profiles.isEmpty())
            plans->addItem("尚未保存方案");
        else
            plans->addItems(profiles.keys());
        plans->setCurrentIndex(qMax(0, plans->findText(key)));
        plans->setEnabled(!profiles.isEmpty());
        loadProfile->setEnabled(!profiles.isEmpty());
        removeProfile->setEnabled(!profiles.isEmpty());
    }

    QString prompt(const QString &title, const QString &initial)
    {
        QInputDialog dialog(this);
        dialog.setWindowTitle(title);
        dialog.setLabelText(title);
        dialog.setTextValue(initial);
        dialog.setOkButtonText("确定");
        dialog.setCancelButtonText("取消");
        PanelStyle::styleDialog(dialog);
        if (auto *input = dialog.findChild<QLineEdit *>())
            input->setMaxLength(48);
        if (dialog.exec() != QDialog::Accepted)
            return {};
        auto name = dialog.textValue().trimmed();
        if (name.isEmpty())
            PanelStyle::information(this, "名称为空", "请输入名称。");
        return name;
    }

    void buildRail(QHBoxLayout *main)
    {
        auto *rail = new QWidget;
        rail->setFixedWidth(224);
        main->insertWidget(0, rail);
        auto *side = new QVBoxLayout(rail);
        side->setContentsMargins(0, 0, 0, 0);
        side->setSpacing(10);
        auto *box = PanelStyle::workspaceSurface(*side, 1);
        box->setContentsMargins(12, 16, 12, 14);
        box->setSpacing(9);
        auto *head = PanelStyle::sectionHeading("我的挂件", Glyph::Panel);
        auto *add = button("新增");
        add->setObjectName("accent");
        add->setAccessibleName("新增挂件");
        head->addWidget(add);
        box->addLayout(head);
        box->addWidget(label("拖动排序，双击重命名", "muted"));
        widgets = new QListWidget;
        widgets->setObjectName("memoRecords");
        widgets->setAccessibleName("挂件列表");
        widgets->setSelectionMode(QAbstractItemView::SingleSelection);
        widgets->setDragDropMode(QAbstractItemView::InternalMove);
        widgets->setDefaultDropAction(Qt::MoveAction);
        widgets->setDragDropOverwriteMode(false);
        widgets->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        widgets->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        widgets->setMinimumHeight(120);
        widgets->setItemDelegate(new TileDelegate(widgets));
        box->addWidget(widgets, 1);
        auto *actions = new QHBoxLayout;
        auto *duplicate = button("复制");
        auto *rename = button("改名");
        removeWidget = button("删除");
        removeWidget->setProperty("destructive", true);
        actions->addWidget(duplicate);
        actions->addWidget(rename);
        actions->addWidget(removeWidget);
        box->addLayout(actions);
        auto *showRow = new QHBoxLayout;
        shown = PanelStyle::toggle("显示此挂件");
        showRow->addWidget(label("显示此挂件"), 1);
        showRow->addWidget(shown);
        box->addLayout(showRow);
        screens = PanelStyle::choiceBox();
        screens->setAccessibleName("目标显示器");
        screens->setObjectName("monitorScreen");
        box->addWidget(screens);
        auto *arrange = new QHBoxLayout;
        vertical = button("按序竖排");
        horizontal = button("按序横排");
        arrange->addWidget(vertical);
        arrange->addWidget(horizontal);
        box->addLayout(arrange);
        for (auto *b : {vertical, horizontal})
        {
            b->setCheckable(true);
            b->setObjectName("metricChoice");
            b->setToolTip("按列表顺序自动排列本屏挂件，再次点击或拖动桌面挂件切回自由布局");
            connect(b, &QPushButton::clicked, this, [this, b](bool on) {
                const auto key = layoutState.active().screen;
                if (on)
                    layoutState.arrangements.insert(key, b == horizontal);
                else
                    layoutState.arrangements.remove(key);
                syncOptions();
            });
        }
        connect(widgets, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
            if (!item)
                return;
            auto index = layoutState.index(item->data(Qt::UserRole).toString());
            if (index < 0 || layoutState.current == index)
                return;
            layoutState.current = index;
            selectWidget();
        });
        connect(widgets->model(), &QAbstractItemModel::rowsMoved, this,
                [this](const QModelIndex &, int first, int, const QModelIndex &, int dest) {
                    int index = dest > first ? dest - 1 : dest;
                    layoutState.widgets.move(first, index);
                    layoutState.current = index;
                    QSignalBlocker guard(widgets);
                    widgets->setCurrentRow(index);
                    selectWidget();
                });
        connect(add, &QPushButton::clicked, this, [this] {
            layoutState.add(view, false);
            updateList();
        });
        connect(duplicate, &QPushButton::clicked, this, [this] {
            layoutState.add(view, true);
            updateList();
        });
        connect(removeWidget, &QPushButton::clicked, this, [this] {
            if (layoutState.widgets.size() <= 1)
                return;
            layoutState.widgets.removeAt(layoutState.current);
            layoutState.current = qMin(layoutState.current, int(layoutState.widgets.size()) - 1);
            if (!anyShown())
                layoutState.active().visible = true;
            updateList();
        });
        connect(widgets, &QListWidget::itemDoubleClicked, rename, &QPushButton::click);
        connect(rename, &QPushButton::clicked, this, [this] {
            QString name = prompt("挂件名称", layoutState.active().name);
            if (name.isEmpty())
                return;
            layoutState.active().name = name;
            updateList();
        });
        connect(shown, &QCheckBox::toggled, this, [this](bool on) {
            layoutState.active().visible = on;
            if (!anyShown())
            {
                layoutState.active().visible = true;
                QSignalBlocker guard(shown);
                shown->setChecked(true);
                QToolTip::showText(shown->mapToGlobal(QPoint()), "至少显示一个挂件。可用系统信息页的总开关隐藏全部。",
                                   shown);
            }
            syncOptions();
        });
        connect(screens, &QComboBox::currentIndexChanged, this, [this] {
            if (screens->currentIndex() < 0)
                return;
            auto &spec = layoutState.active();
            auto *target = findScreen(screens->currentData().toString());
            if (!target)
            {
                populateScreens();
                return;
            }
            layoutState.place(view, spec, target);
            populateScreens();
            syncOptions();
        });
        auto topology = [this] {
            populateScreens();
            updateRows();
        };
        connect(qApp, &QGuiApplication::screenAdded, this, topology);
        connect(qApp, &QGuiApplication::screenRemoved, this, topology);

        auto *card = PanelStyle::workspaceSurface(*side);
        card->setContentsMargins(12, 14, 12, 14);
        card->setSpacing(8);
        card->addLayout(PanelStyle::sectionHeading("布局方案", Glyph::Folder));
        plans = PanelStyle::choiceBox();
        plans->setObjectName("monitorProfiles");
        plans->setAccessibleName("已存方案");
        plans->setPlaceholderText("尚未保存方案");
        card->addWidget(plans);
        auto *row = new QHBoxLayout;
        loadProfile = button("载入");
        removeProfile = button("删除方案");
        row->addWidget(loadProfile);
        row->addWidget(removeProfile);
        card->addLayout(row);
        auto *save = button("保存方案…");
        save->setAccessibleName("保存方案");
        card->addWidget(save);
        refreshPlans();
        connect(save, &QPushButton::clicked, this, [this] {
            auto name = prompt("方案名称", profiles.isEmpty() ? QString() : plans->currentText());
            if (name.isEmpty())
                return;
            if (profiles.contains(name) &&
                !PanelStyle::confirm(this, "覆盖方案", "覆盖已有方案「" + name + "」？", "覆盖"))
                return;
            profiles.insert(name, layoutState);
            saveProfiles(profiles);
            refreshPlans(name);
        });
        connect(loadProfile, &QPushButton::clicked, this, [this] {
            if (!profiles.contains(plans->currentText()))
                return;
            layoutState = profiles.value(plans->currentText());
            updateList();
        });
        connect(removeProfile, &QPushButton::clicked, this, [this] {
            QString name = plans->currentText();
            if (!profiles.contains(name) ||
                !PanelStyle::confirm(this, "删除方案", "删除「" + name + "」？当前桌面布局将保留。", "删除"))
                return;
            profiles.remove(name);
            saveProfiles(profiles);
            refreshPlans();
        });
    }
    bool anyShown() const
    {
        return std::any_of(layoutState.widgets.cbegin(), layoutState.widgets.cend(), [](auto &w) { return w.visible; });
    }

    void refreshLive()
    {
        if (lastDisplay != layoutState.active().screen)
        {
            populateScreens();
            updateRows();
        }
        const auto size = layoutState.active().bounds(view).size();
        dimensions->setText(QString("%1 × %2").arg(size.width()).arg(size.height()));
        const auto flow = layoutState.arrangements.constFind(layoutState.active().screen);
        vertical->setChecked(flow != layoutState.arrangements.cend() && !flow.value());
        horizontal->setChecked(flow != layoutState.arrangements.cend() && flow.value());
        previewData = view;
        preview->update();
        if (tabs->currentIndex() == StylesPage)
            for (auto *item : samples)
                item->update();
        for (int i = 0; i < Count; ++i)
        {
            auto text = view.value(Metric(i));
            readings[i]->setText(text);
            metrics[i]->setAccessibleDescription(description(Metric(i)) + "  " + text);
        }
        if (tabs->currentIndex() == HardwarePage)
            for (auto &fn : updateHardware)
                fn();
    }

    void syncOptions()
    {
        const QSignalBlocker block(styleBox);
        styleBox->setCurrentIndex(style);
        for (int i = 0; i < samples.size(); ++i)
            samples.at(i)->setChecked(style == i);
        for (auto &fn : sync)
            fn();
        const auto c = colors(o);
        count->setText(QString("已选 %1 / %2").arg(o.items.size()).arg(int(Count)));
        hint->setText(!layoutState.active().visible ? "当前挂件已隐藏，开启后可在桌面查看。"
                      : o.through                   ? "已开穿透，可在「系统信息」选中此挂件解除。"
                                                    : "桌面同步预览，取消将恢复原布局。");
        for (int i = 0; i < Count; ++i)
        {
            int index = int(o.items.indexOf(Metric(i)));
            metrics[i]->setChecked(index >= 0);
            metrics[i]->setText(index < 0 ? title(Metric(i)) : QString::number(index + 1) + "  " + title(Metric(i)));
            swatches[i]->shade = c.inks[i];
            swatches[i]->update();
        }
        global[0]->shade = c.surface;
        global[1]->shade = c.text;
        global[2]->shade = o.accent.isValid() ? o.accent : c.inks[Cpu];
        global[3]->shade = o.border.isValid() ? o.border : c.rule;
        for (auto *b : global)
            b->update();
        for (int i = 0; i < palettes.size(); ++i)
            palettes[i]->setChecked(o.palette == i);
        bool rebuild = order->count() != o.items.size();
        for (int i = 0; !rebuild && i < order->count(); ++i)
            rebuild = order->tabData(i).toInt() != int(o.items[i]);
        if (rebuild)
        {
            QSignalBlocker guard(order);
            while (order->count())
                order->removeTab(0);
            for (auto m : o.items)
                order->setTabData(order->addTab(title(m)), int(m));
        }
        auto &spec = layoutState.active();
        spec.options = o;
        spec.style = style;
        updateRows();
        if (ready)
            live = true;
        applyLive(live);
        refreshLive();
    }

    ColorButton *colorPicker(const QString &name, QColor &target)
    {
        auto *b = new ColorButton(name);
        connect(b, &QPushButton::clicked, this, [this, b, &target, name] {
            const QColor original = target;
            QColorDialog dialog(b->shade, this);
            dialog.setWindowTitle(name);
            dialog.setOption(QColorDialog::DontUseNativeDialog);
            connect(&dialog, &QColorDialog::currentColorChanged, this, [this, &target](QColor color) {
                target = color;
                syncOptions();
            });
            if (dialog.exec() == QDialog::Accepted)
                target = dialog.selectedColor();
            else
                target = original;
            syncOptions();
        });
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(b, &QWidget::customContextMenuRequested, this, [this, &target] {
            target = QColor();
            syncOptions();
        });
        return b;
    }

    void slider(QVBoxLayout *box, QString name, int &value, int minimum, int maximum, QString unit = "%")
    {
        auto *row = new QHBoxLayout;
        auto *title = label(name);
        title->setFixedWidth(92);
        row->addWidget(title);
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setObjectName("appearanceSlider");
        slider->setAccessibleName(name);
        slider->setMinimumHeight(26);
        slider->setRange(minimum, maximum);
        slider->setPageStep(unit == "%" ? 10 : 2);
        row->addWidget(slider, 1);
        auto *amount = label("", "workspaceField");
        amount->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        amount->setFixedWidth(50);
        row->addWidget(amount);
        box->addLayout(row);
        sync << [slider, amount, &value, unit] {
            QSignalBlocker block(slider);
            slider->setValue(value);
            amount->setText(value < 0 ? QStringLiteral("自动") : QString::number(value) + unit);
        };
        connect(slider, &QSlider::valueChanged, this, [this, &value](int n) {
            value = n;
            syncOptions();
        });
    }

    void toggle(QVBoxLayout *box, QString name, bool &value)
    {
        auto *row = new QHBoxLayout;
        auto *check = PanelStyle::toggle(name);
        check->setProperty("deskFocusRing", true);
        row->addWidget(label(name), 1);
        row->addWidget(check);
        box->addLayout(row);
        sync << [check, &value] {
            QSignalBlocker block(check);
            check->setChecked(value);
        };
        connect(check, &QCheckBox::toggled, this, [this, &value](bool on) {
            value = on;
            syncOptions();
        });
    }

    void buildPreview(QHBoxLayout *main)
    {
        auto *box = PanelStyle::workspaceSurface(*main, 42);
        box->setSpacing(10);
        auto *head = PanelStyle::sectionHeading("实时预览", Glyph::Device);
        dimensions = label("", "muted");
        head->addWidget(dimensions);
        box->addLayout(head);
        preview = new Preview(previewData, o, style);
        box->addWidget(preview, 1);
        auto *row = new QHBoxLayout;
        row->addWidget(label("展示样式"));
        styleBox = PanelStyle::choiceBox();
        styleBox->setObjectName("monitorStyle");
        styleBox->setAccessibleName("选择展示样式");
        styleBox->addItems(styleNames);
        row->addWidget(styleBox, 1);
        connect(styleBox, &QComboBox::currentIndexChanged, this, [this](int i) {
            style = i;
            syncOptions();
        });
        box->addLayout(row);
        slider(box, "大小", o.scale, 65, 200);
        slider(box, "整体不透明度", o.opacity, 20, 100);
        slider(box, "背景不透明度", o.backgroundOpacity, 0, 100);
        box->addWidget(PanelStyle::sectionDivider());
        toggle(box, "始终置顶", o.pinned);
        toggle(box, "贴边吸附", o.snap);
        toggle(box, "鼠标穿透", o.through);
        hint = label("", "muted");
        hint->setWordWrap(true);
        box->addWidget(hint);
    }

    QVBoxLayout *addPage(const QString &name)
    {
        tabs->addTab(name);
        auto *page = new QWidget;
        pages->addWidget(page);
        auto *box = new QVBoxLayout(page);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(10);
        return box;
    }

    void buildMetrics()
    {
        auto *box = addPage("显示指标");
        auto *presets = new QHBoxLayout;
        box->addLayout(presets);
        auto preset = [&](const QString &name, QList<Metric> items) {
            auto *b = button(name);
            presets->addWidget(b);
            connect(b, &QPushButton::clicked, this, [this, items] {
                o.items = items;
                syncOptions();
            });
        };
        preset("常用", Options().items);
        preset("游戏", {Cpu, Gpu, Ram, Dedicated, Temperature, Power});
        preset("存储", {Disk, Read, Write, Drive, DriveFree});
        preset("网络", {Down, Up});
        count = label("", "muted");
        presets->addWidget(count, 1, Qt::AlignRight);
        auto *help = label("拖动下方标签调整顺序，点击色点单独配色。", "muted");
        help->setWordWrap(true);
        box->addWidget(help);
        order = PanelStyle::sectionTabs();
        order->setObjectName("metricOrder");
        order->setAccessibleName("拖动调整指标顺序");
        order->setMovable(true);
        order->setUsesScrollButtons(true);
        order->setElideMode(Qt::ElideNone);
        order->setStyleSheet("QTabBar#metricOrder::tab{padding:5px 10px;margin-right:4px;background:" +
                             PanelStyle::cssColor(PanelStyle::tokens().control) +
                             ";} QTabBar#metricOrder::tab:selected{background:" +
                             PanelStyle::cssColor(PanelStyle::tokens().midlight) + ";}");
        order->setCursor(Qt::OpenHandCursor);
        box->addWidget(order);
        connect(order, &QTabBar::tabMoved, this, [this](int from, int to) {
            o.items.move(from, to);
            syncOptions();
        });
        auto *body = scrollBody(*box);
        body->setSpacing(2);
        QBoxLayout *pair = nullptr;
        for (int i = 0; i < Count; ++i)
        {
            auto m = Metric(i);
            auto *row = new QHBoxLayout;
            row->setSpacing(4);
            auto *swatch = swatches[i] = colorPicker(title(m) + "颜色", o.inks[m]);
            row->addWidget(swatch);
            auto *b = metrics[i] = button(title(m));
            b->setMinimumWidth(104);
            b->setAccessibleName(title(m));
            b->setObjectName("metricChoice");
            b->setToolTip(description(m));
            b->setCheckable(true);
            row->addWidget(b, 1);
            auto *reading = readings[i] = label("", "metricDetail");
            reading->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            reading->setFixedWidth(90);
            row->addWidget(reading);
            if (i % 2 == 0)
                pair = PanelStyle::adaptiveRow(*body, 480, 6);
            pair->addLayout(row, 1);
            connect(b, &QPushButton::clicked, this, [this, m](bool on) {
                if (on)
                    o.items.append(m);
                else if (o.items.size() > 1)
                    o.items.removeOne(m);
                syncOptions();
            });
        }
        auto *note = label(
            "「—」表示等待采样或设备未提供读数。图形优先按百分比或容量绘制，速率、频率和功耗等按最近 30 秒峰值缩放。",
            "muted");
        note->setWordWrap(true);
        box->addWidget(note);
    }

    void buildPalette()
    {
        auto *body = scrollBody(*addPage("配色"));
        body->addLayout(PanelStyle::sectionHeading("预设配色", Glyph::Pipette));
        auto *grid = new QGridLayout;
        body->addLayout(grid);
        for (int i = 0; i < paletteNames.size(); ++i)
        {
            auto *b = button(paletteNames[i]);
            b->setObjectName("metricChoice");
            b->setCheckable(true);
            b->setMinimumHeight(42);
            Options preset;
            preset.palette = i;
            const auto colorset = colors(preset);
            QPixmap sample(114, 60);
            sample.fill(Qt::transparent);
            QPainter painter(&sample);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setBrush(colorset.surface);
            painter.setPen(colorset.rule);
            painter.drawRoundedRect(1, 1, 112, 58, 14, 14);
            for (int k = 0; k < 3; ++k)
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(colorset.inks[k]);
                painter.drawEllipse(QPointF(27 + k * 30, 30), 10, 10);
            }
            painter.end();
            b->setIcon(QIcon(sample));
            b->setIconSize({57, 30});
            palettes << b;
            grid->addWidget(b, i / 2, i % 2);
            connect(b, &QPushButton::clicked, this, [this, i] {
                o.palette = i;
                o.text = o.surface = o.accent = QColor();
                syncOptions();
            });
        }
        body->addSpacing(8);
        body->addWidget(PanelStyle::sectionDivider());
        body->addLayout(PanelStyle::sectionHeading("自定义颜色", Glyph::Settings));
        auto picker = [&](int i, const QString &name, QColor &target) {
            auto *row = new QHBoxLayout;
            row->addWidget(label(name), 1);
            global[i] = colorPicker(name, target);
            row->addWidget(global[i]);
            auto *reset = button("默认");
            reset->setAccessibleName("重置" + name);
            connect(reset, &QPushButton::clicked, this, [this, &target] {
                target = QColor();
                syncOptions();
            });
            row->addWidget(reset);
            body->addLayout(row);
        };
        picker(0, "背景颜色", o.surface);
        picker(1, "文字颜色", o.text);
        picker(2, "统一图表色", o.accent);
        auto *note = label("单独设置的指标颜色优先使用。右键点击色点可恢复默认。", "muted");
        note->setWordWrap(true);
        body->addWidget(note);
        auto *clear = button("清除单项配色");
        body->addWidget(clear);
        connect(clear, &QPushButton::clicked, this, [this] {
            o.inks.fill(QColor());
            syncOptions();
        });
    }

    void buildStyles()
    {
        auto *box = addPage("样式");
        auto *brief = label("点击切换样式。缩略图展示前几项指标的实时读数。", "muted");
        brief->setWordWrap(true);
        box->addWidget(brief);
        auto *grid = new QGridLayout;
        grid->setSpacing(8);
        box->addLayout(grid, 1);
        const QList<int> modes{Dial,  Layers, Matrix, Ridges,   Spectrum, Orbit,
                               Tiles, Gauges, Trends, Capsules, Segments, Strip};
        samples.resize(styleNames.size());
        for (int i = 0; i < modes.size(); ++i)
        {
            int mode = modes.at(i);
            auto *sample = new StyleSample(previewData, o, mode);
            samples[mode] = sample;
            grid->addWidget(sample, i / 3, i % 3);
            connect(sample, &QPushButton::clicked, this, [this, mode] {
                style = mode;
                syncOptions();
            });
        }
    }

    void buildAppearance()
    {
        auto *body = scrollBody(*addPage("外观"));
        auto *head = PanelStyle::sectionHeading("字体与排版", Glyph::Rename);
        auto *reset = button("重置外观");
        head->addWidget(reset);
        body->addLayout(head);
        auto *row = new QHBoxLayout;
        auto *font = PanelStyle::choiceBox();
        font->setObjectName("monitorFont");
        font->setAccessibleName("挂件字体");
        font->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        font->setMinimumContentsLength(8);
        font->addItem("跟随应用字体", QString{});
        for (const auto &family : QFontDatabase::families())
            if (!QFontDatabase::isPrivateFamily(family) && !family.startsWith('@'))
                font->addItem(family, family);
        row->addWidget(label("挂件字体"));
        row->addSpacing(36);
        row->addWidget(font, 1);
        body->addLayout(row);
        sync << [this, font] {
            QSignalBlocker guard(font);
            font->setCurrentIndex(qMax(0, font->findData(o.fontFamily)));
        };
        connect(font, &QComboBox::currentIndexChanged, this, [this, font] {
            o.fontFamily = font->currentData().toString();
            syncOptions();
        });
        slider(body, "基础字号", o.fontSize, 10, 32, " px");
        slider(body, "指标间距", o.spacing, 0, 32, " px");
        body->addWidget(PanelStyle::sectionDivider());
        body->addLayout(PanelStyle::sectionHeading("边框与背景", Glyph::Panel));
        slider(body, "圆角", o.radius, -1, 48, " px");
        slider(body, "边框宽度", o.borderWidth, 0, 6, " px");
        auto *border = new QHBoxLayout;
        border->addWidget(label("边框颜色"), 1);
        global[3] = colorPicker("边框颜色", o.border);
        border->addWidget(global[3]);
        auto *clear = button("自动配色");
        border->addWidget(clear);
        body->addLayout(border);
        connect(clear, &QPushButton::clicked, this, [this] {
            o.border = QColor();
            syncOptions();
        });
        toggle(body, "背景模糊", o.blur);
        auto *note = label(
            "开启模糊后，底色变淡，可用「背景不透明度」调整深浅。实际模糊效果取决于 Windows 的透明效果设置。", "muted");
        note->setWordWrap(true);
        body->addWidget(note);
        body->addWidget(PanelStyle::sectionDivider());
        auto *help =
            label("拖动桌面挂件的边缘或四角可等比缩放，拖动中间区域可移动。开启鼠标穿透时请先解除穿透。", "muted");
        help->setWordWrap(true);
        body->addWidget(help);
        connect(reset, &QPushButton::clicked, this, [this] {
            const Options defaults;
            o.fontFamily.clear();
            o.fontSize = defaults.fontSize;
            o.spacing = defaults.spacing;
            o.radius = defaults.radius;
            o.borderWidth = defaults.borderWidth;
            o.border = QColor();
            o.blur = false;
            syncOptions();
        });
    }

    void buildHardware()
    {
        auto *body = scrollBody(*addPage("硬件信息"));
        const auto &s = view.latest;
        auto item = [&](const QString &name, std::function<QString()> read) {
            auto *row = new QHBoxLayout;
            auto *key = label(name, "muted");
            key->setFixedWidth(88);
            row->addWidget(key, 0, Qt::AlignTop);
            auto *v = label("");
            v->setAccessibleName(name);
            v->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            v->setWordWrap(true);
            row->addWidget(v, 1);
            updateHardware << [read, v] {
                const auto value = read();
                v->setText(value.isEmpty() ? "—" : value);
            };
            body->addLayout(row);
        };
        const auto bytes = [](quint64 n) {
            return n ? QLocale::c().formattedDataSize(n, 1, QLocale::DataSizeIecFormat) : QStringLiteral("—");
        };
        body->addLayout(PanelStyle::sectionHeading("处理器与内存", Glyph::Activity));
        item("处理器", [&s] { return s.cpuName; });
        item("核心与线程", [&s] {
            return (s.cores ? QString("%1 核心  ·  ").arg(s.cores) : QString()) +
                   (s.threads ? QString("%1 逻辑处理器").arg(s.threads) : QString());
        });
        item("报告频率", [this] { return view.value(CpuClock); });
        item("物理内存", [&s, bytes] { return bytes(s.usedBytes) + " / " + bytes(s.totalBytes); });
        body->addWidget(PanelStyle::sectionDivider());
        body->addLayout(PanelStyle::sectionHeading("显卡与传感器", Glyph::Device));
        item("显示适配器", [&s] { return s.gpuName; });
        item("专用显存合计", [this, &s, bytes] { return view.value(Dedicated) + " / " + bytes(s.dedicatedCapacity); });
        item("传感器来源", [&s] {
            if (!s.gpuSensorsRequested)
                return QStringLiteral("等待采样");
            return s.sensorName.isEmpty() ? QStringLiteral("未检测到可用的 NVIDIA 驱动接口") : s.sensorName;
        });
        item("温度 / 功耗", [this] { return view.value(Temperature) + "  /  " + view.value(Power); });
        item("频率 / 风扇", [this] { return view.value(GpuClock) + "  /  " + view.value(Fan); });
        body->addWidget(PanelStyle::sectionDivider());
        body->addLayout(PanelStyle::sectionHeading("存储与网络", Glyph::Network));
        item("系统盘剩余", [&s, bytes, this] {
            return s.drive + "   " + view.value(DriveFree) + " / " + bytes(quint64(qMax(0., s.driveTotal)));
        });
        item("活动网卡", [&s] { return s.adapters.isEmpty() ? s.networkDetail : s.adapters; });
        item("电源状态", [&s, this] { return s.power + (s.battery >= 0 ? "  ·  " + view.value(Battery) : QString()); });
        item("运行时间", [this] { return view.value(Uptime); });
    }

  public:
    void geometryUpdated()
    {
        o.scale = layoutState.active().options.scale;
        for (auto &fn : sync)
            fn();
        updateRows();
        refreshLive();
    }

    Editor(QWidget *owner, const View &v, Layout &state, Profiles &saved, bool &show, int page,
           std::function<void(bool)> callback)
        : QDialog(owner), view(v), layoutState(state), profiles(saved), applyLive(std::move(callback)),
          o(state.active().options), style(state.active().style)
    {
        live = page != HardwarePage;
        setWindowModality(Qt::WindowModal);
        setWindowFlag(Qt::WindowStaysOnTopHint, true);
        setWindowTitle("桌面监控");
        setObjectName("monitorEditor");
        setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        PanelStyle::styleDialog(*this);
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(8, 8, 8, 14);
        root->setSpacing(4);
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        auto *body = new QWidget;
        body->setMinimumWidth(966);
        scroll->setWidget(body);
        body->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        root->addWidget(scroll, 1);
        auto *main = new QHBoxLayout(body);
        main->setContentsMargins(8, 8, 8, 10);
        main->setSpacing(14);
        buildPreview(main);
        auto *box = PanelStyle::workspaceSurface(*main, 58);
        tabs = PanelStyle::sectionTabs();
        tabs->setExpanding(true);
        tabs->setAccessibleName("监控设置分区");
        box->addWidget(tabs);
        box->addWidget(PanelStyle::sectionDivider());
        pages = new QStackedLayout;
        box->addLayout(pages, 1);
        buildMetrics();
        buildStyles();
        buildPalette();
        buildAppearance();
        buildHardware();
        buildRail(main);
        connect(tabs, &QTabBar::currentChanged, this, [this](int i) {
            pages->setCurrentIndex(i);
            if (i != HardwarePage)
                live = true;
            applyLive(live);
            refreshLive();
        });
        updateList();
        tabs->setCurrentIndex(page);
        auto *bottom = new QHBoxLayout;
        bottom->setContentsMargins(8, 0, 8, 0);
        root->addLayout(bottom);
        auto *reset = button("恢复默认");
        connect(reset, &QPushButton::clicked, this, [this] {
            o = Options{};
            style = Gauges;
            syncOptions();
        });
        bottom->addWidget(reset);
        bottom->addSpacing(8);
        auto *enable = PanelStyle::toggle("保存后显示到桌面");
        enable->setChecked(show);
        connect(enable, &QCheckBox::toggled, this, [&show](bool on) { show = on; });
        bottom->addWidget(enable);
        bottom->addWidget(label("保存后显示到桌面", "muted"));
        bottom->addStretch();
        auto *cancel = button("取消");
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        bottom->addWidget(cancel);
        auto *apply = button("保存设置");
        apply->setObjectName("accent");
        apply->setDefault(true);
        connect(apply, &QPushButton::clicked, this, &QDialog::accept);
        bottom->addWidget(apply);
        syncOptions();
        ready = true;
        connect(&timer, &QTimer::timeout, this, [this] { refreshLive(); });
        timer.start(1000);
        resize(QSize(1250, 756).boundedTo(owner->screen()->availableSize() - QSize(32, 60)));
    }
};
} // namespace

bool editOptions(QWidget *owner, const View &view, Layout &state, Profiles &saved, bool &show, int page,
                 std::function<void(bool)> preview, std::function<void()> &geometryChanged)
{
    Editor editor(owner, view, state, saved, show, page, std::move(preview));
    geometryChanged = [&editor] { editor.geometryUpdated(); };
    const auto result = editor.exec();
    geometryChanged = {};
    return result == QDialog::Accepted;
}
} // namespace Monitor
