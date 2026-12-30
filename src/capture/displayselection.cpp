#include "displayselection.h"
#include "ui/panelstyle.h"
#include "ui/actionscene.h"
#include <QtGui/qscreen_platform.h>
#include <QtWidgets>
#include <algorithm>
#include <windows.h>

namespace
{
std::optional<DesktopDisplay> displayForMonitor(HMONITOR monitor)
{
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(monitor, &info))
        return std::nullopt;
    const auto &r = info.rcMonitor;
    return DesktopDisplay{QString::fromWCharArray(info.szDevice),
                          QRect(r.left, r.top, r.right - r.left, r.bottom - r.top),
                          bool(info.dwFlags & MONITORINFOF_PRIMARY)};
}
}

QList<DesktopDisplay> desktopDisplays()
{
    QList<DesktopDisplay> displays;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        if (const auto display = displayForMonitor(monitor))
            reinterpret_cast<QList<DesktopDisplay> *>(data)->append(*display);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&displays));
    std::sort(displays.begin(), displays.end(), [](const DesktopDisplay &a, const DesktopDisplay &b) {
        return a.device < b.device;
    });
    return displays;
}

std::optional<DesktopDisplay> desktopDisplayFor(QScreen &screen)
{
    if (auto *platform = screen.nativeInterface<QNativeInterface::QWindowsScreen>())
        return displayForMonitor(platform->handle());
    return std::nullopt;
}

QList<DesktopDisplay> defaultCaptureDisplays(const QList<DesktopDisplay> &displays,
                                             std::optional<QPoint> cursor, bool multi)
{
    if (displays.size() <= 1 || (multi && displays.size() == 2))
        return displays;
    const auto underCursor = std::find_if(displays.cbegin(), displays.cend(), [cursor](const DesktopDisplay &d) {
        return cursor && d.bounds.contains(*cursor);
    });
    if (underCursor != displays.cend())
        return {*underCursor};
    const auto primary = std::find_if(displays.cbegin(), displays.cend(), [](const DesktopDisplay &d) {
        return d.primary;
    });
    return {primary == displays.cend() ? displays.first() : *primary};
}

DisplayPreview::DisplayPreview()
{
    setLayout(new QGridLayout);
    layout()->setContentsMargins(0,98,0,0);
    refresh();
}

void DisplayPreview::refresh()
{
    screens = desktopDisplays();
    selected.clear();
    customized = false;
    for (const auto &s : screens)
        if (screens.size() <= 2 || s.primary)
            selected.append(s.device);
    if (selected.isEmpty() && !screens.isEmpty())
        selected.append(screens.first().device);
    rebuild();
}

void DisplayPreview::setMulti(bool enabled)
{
    multi = enabled;
    rebuild();
}

void DisplayPreview::rebuild()
{
    auto *grid = static_cast<QGridLayout *>(layout());
    while (auto *item = grid->takeAt(0))
    {
        delete item->widget();
        delete item;
    }
    if (!multi)
    {
        auto *tip = new QLabel("截图时自动选择鼠标所在的屏幕");
        tip->setObjectName("muted");
        grid->addWidget(tip,0,0,Qt::AlignCenter);
    }
    else
    {
        for (int i=0; i<screens.size(); ++i)
        {
            const auto &s = screens[i];
            const QString name = QString("显示器 %1%2").arg(i+1).arg(s.primary ? "（主）" : "");
            auto *box = new QCheckBox(name);
            box->setChecked(selected.contains(s.device));
            grid->addWidget(box,i/2,i%2,Qt::AlignCenter);
            connect(box,&QCheckBox::toggled,this,[this,box,device=s.device](bool checked){
                if (!checked && selected.size()==1)
                {
                    QSignalBlocker blocker(box);
                    box->setChecked(true);
                    return;
                }
                customized = true;
                if (checked)
                    selected.append(device);
                else
                    selected.removeAll(device);
                update();
            });
        }
    }
    update();
}

QList<DesktopDisplay> DisplayPreview::selection(const QList<DesktopDisplay> &available) const
{
    QList<DesktopDisplay> result;
    if (multi && customized && selectedDisplaysAvailable(screens,available))
        for (const auto &s : screens)
            if (selected.contains(s.device))
                result.append(s);
    return result;
}

void DisplayPreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    QRect bounds;
    for (const auto &s : screens)
        bounds |= s.bounds;
    if (bounds.isEmpty())
        return;
    const auto &t = PanelStyle::tokens();
    const auto image = PanelStyle::landscape(PanelStyle::darkTheme(), QSizeF(width(), 90) * devicePixelRatioF());
    const qreal scale = qMin((width()-8.)/bounds.width(),90./bounds.height());
    for (int i=0; i<screens.size(); ++i)
    {
        const auto &s = screens[i];
        auto center = QPointF(width()/2.,45) + QPointF(s.bounds.center()-bounds.center())*scale;
        const QSizeF size = QSizeF(s.bounds.size())*scale;
        QRectF rect(center - QPointF(size.width()/2,size.height()/2),size);
        rect.adjust(4,3,-4,-12);
        if (rect.width()<12 || rect.height()<10)
            continue;
        p.save();
        if (multi && !selected.contains(s.device))
            p.setOpacity(.38);
        p.setPen(Qt::NoPen);
        p.setBrush(t.scrollbar);
        p.drawRect(QRectF(center.x()-5,rect.bottom(),10,6));
        p.drawRoundedRect(QRectF(center.x()-15,rect.bottom()+5,30,3),1.5,1.5);
        p.setBrush(PanelStyle::darkTheme() ? t.iconInk : t.text);
        p.drawRoundedRect(rect,6,6);
        rect.adjust(3,3,-3,-3);
        QPainterPath mask;
        mask.addRoundedRect(rect,3,3);
        p.setClipPath(mask);
        const qreal unit = image.width()/qreal(bounds.width());
        p.drawPixmap(rect,image,QRectF((s.bounds.left()-bounds.left())*unit,0,s.bounds.width()*unit,image.height()));
        const QRectF badge(rect.left()+5,rect.top()+5,20,18);
        p.setBrush(QColor(10,30,60,155));
        p.drawRoundedRect(badge,4,4);
        p.setPen(Qt::white);
        p.drawText(badge,Qt::AlignCenter,QString::number(i+1));
        p.restore();
    }
}

QList<DesktopDisplay> chooseCaptureDisplays(const QList<DesktopDisplay> &displays,
                                            const QList<DesktopDisplay> &initial, const QString &title, QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    PanelStyle::styleDialog(dialog);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->addWidget(new QLabel("选择至少一块显示器。"));
    auto *list = new QListWidget;
    list->setAccessibleName("显示器列表");
    list->setMinimumWidth(310);
    list->setUniformItemSizes(true);
    for (const auto &display : displays)
    {
        QString device = display.device;
        const auto prefix = QStringLiteral("\\\\.\\DISPLAY");
        if (device.startsWith(prefix))
            device.remove(0, prefix.size());
        const QString label = QStringLiteral("%1%2 · %3 × %4 · (%5, %6)")
            .arg(QStringLiteral("显示器 %1").arg(device), display.primary ? QStringLiteral("（主屏）") : QString{})
            .arg(display.bounds.width()).arg(display.bounds.height()).arg(display.bounds.x()).arg(display.bounds.y());
        auto *item = new QListWidgetItem(label, list);
        const bool selected = std::any_of(initial.cbegin(), initial.cend(), [&](const DesktopDisplay &d) {
            return d.device == display.device;
        });
        item->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
        if (selected)
            list->setCurrentItem(item);
    }
    list->setFixedHeight(qMin(list->sizeHintForRow(0) * list->count() + 2 * list->frameWidth(), 240));
    layout->addWidget(list);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *accept = buttons->button(QDialogButtonBox::Ok);
    accept->setText("确认");
    accept->setObjectName("accent");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    layout->addWidget(buttons);
    auto selectedDisplays = [&] {
        QList<DesktopDisplay> selected;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked)
                selected.append(displays.at(i));
        return selected;
    };
    QObject::connect(list, &QListWidget::itemChanged, &dialog, [&] {
        accept->setEnabled(!selectedDisplays().isEmpty());
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    accept->setEnabled(!initial.isEmpty());
    list->setFocus();
    if (auto *screen = QGuiApplication::screenAt(QCursor::pos()))
    {
        dialog.setScreen(screen);
        dialog.adjustSize();
        dialog.move(screen->availableGeometry().center() - dialog.rect().center());
    }
    return dialog.exec() == QDialog::Accepted ? selectedDisplays() : QList<DesktopDisplay>{};
}

bool displayAvailable(const DesktopDisplay &display, const QList<DesktopDisplay> &available)
{
    return std::any_of(available.cbegin(), available.cend(), [&](const DesktopDisplay &candidate) {
        return candidate.device == display.device && candidate.bounds == display.bounds;
    });
}

bool selectedDisplaysAvailable(const QList<DesktopDisplay> &selected, const QList<DesktopDisplay> &available)
{
    return std::all_of(selected.cbegin(), selected.cend(), [&](const DesktopDisplay &display) {
        return displayAvailable(display, available);
    });
}

QList<QRect> displayBounds(const QList<DesktopDisplay> &displays)
{
    QList<QRect> bounds;
    for (const auto &display : displays)
        bounds.append(display.bounds);
    return bounds;
}

QList<QRect> displayMasks(const QRect &area, const QList<QRect> &displays)
{
    QRegion uncovered(area);
    for (const auto &display : displays)
        uncovered -= display;
    const QRegion relative = uncovered.translated(-area.topLeft());
    return {relative.begin(), relative.end()};
}
