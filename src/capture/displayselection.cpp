#include "displayselection.h"
#include "ui/panelstyle.h"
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
