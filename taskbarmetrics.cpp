#include "taskbarmetrics.h"
#include <QPainter>
#include <QSettings>
#include <QScopeGuard>
#include <QtMath>
#include <algorithm>
#include <windows.h>
#include <ole2.h>
#include <wrl/client.h>
#include <UIAutomation.h>

namespace
{
using Microsoft::WRL::ComPtr;
QRect bounds(RECT r)
{
    return {int(r.left), int(r.top), int(r.right - r.left), int(r.bottom - r.top)};
}

struct TaskbarSpace
{
    HWND bar{};
    QRect area;
    QList<QRect> occupied;
};

// Read Explorer's accessibility tree off the GUI thread. A cached request collects
// button bounds in one cross-process query, including centered apps and Widgets.
TaskbarSpace availableSpace()
{
    TaskbarSpace result;
    HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    RECT frame{};
    MONITORINFO monitor{sizeof(monitor)};
    if (!bar || !IsWindowVisible(bar) || !GetWindowRect(bar, &frame) ||
        !GetMonitorInfoW(MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST), &monitor))
        return {};
    QRect area = bounds(frame).intersected(bounds(monitor.rcMonitor));
    if (area.height() < 18 || area.width() < area.height())
        return {};
    HWND foreground = GetForegroundWindow();
    wchar_t cls[80]{};
    RECT front{};
    GetClassNameW(foreground, cls, 80);
    if (foreground != bar && wcscmp(cls, L"Progman") && wcscmp(cls, L"WorkerW") &&
        GetWindowRect(foreground, &front) && bounds(front).contains(bounds(monitor.rcMonitor)))
        return {};

    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized))
        return {};
    const auto cleanup = qScopeGuard([] { CoUninitialize(); });
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCondition> all;
    ComPtr<IUIAutomationCacheRequest> cache;
    ComPtr<IUIAutomationElementArray> children;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))) ||
        FAILED(automation->ElementFromHandle(bar, &root)) || FAILED(automation->CreateTrueCondition(&all)) ||
        FAILED(automation->CreateCacheRequest(&cache)) ||
        FAILED(cache->AddProperty(UIA_ControlTypePropertyId)) ||
        FAILED(cache->AddProperty(UIA_BoundingRectanglePropertyId)) ||
        FAILED(root->FindAllBuildCache(TreeScope_Descendants, all.Get(), cache.Get(), &children)))
        return {};
    int count = 0;
    children->get_Length(&count);
    for (int i = 0; i < count; ++i)
    {
        ComPtr<IUIAutomationElement> element;
        CONTROLTYPEID type{};
        RECT r{};
        if (FAILED(children->GetElement(i, &element)) || FAILED(element->get_CachedControlType(&type)) ||
            (type != UIA_ButtonControlTypeId && type != UIA_ListItemControlTypeId &&
             type != UIA_MenuItemControlTypeId && type != UIA_CheckBoxControlTypeId &&
             type != UIA_EditControlTypeId) || FAILED(element->get_CachedBoundingRectangle(&r)))
            continue;
        const QRect occupied = area.intersected(bounds(r));
        if (!occupied.isEmpty())
            result.occupied.append(occupied);
    }
    if (result.occupied.isEmpty())
        return {};
    RECT tray{};
    if (GetWindowRect(FindWindowExW(bar, nullptr, L"TrayNotifyWnd", nullptr), &tray))
        result.occupied.append(bounds(tray));
    result.area = area;
    result.bar = bar;
    return result;
}

QString rate(double bytes)
{
    const char *units[] = {"B/s", "KB/s", "MB/s", "GB/s"};
    int unit = 0;
    while (bytes >= 1024 && unit < 3)
    {
        bytes /= 1024;
        ++unit;
    }
    return QString::number(bytes, 'f', unit && bytes < 10 ? 1 : 0) + " " + units[unit];
}

bool isNetwork(TaskMetric metric)
{
    return metric == TaskMetric::Download || metric == TaskMetric::Upload;
}

double sampleValue(TaskMetric metric, const SystemSample &s)
{
    switch (metric)
    {
    case TaskMetric::Download: return s.download;
    case TaskMetric::Upload:   return s.upload;
    case TaskMetric::Cpu:      return s.cpu;
    case TaskMetric::Memory:   return s.memory;
    case TaskMetric::Gpu:      return s.gpu;
    }
    return -1;
}

QString displayValue(TaskMetric metric, double value)
{
    if (value < 0)
        return QStringLiteral("—");
    return isNetwork(metric) ? rate(value) : QString::number(qRound(value)) + "%";
}

struct MetricColors
{
    QColor surface, label, divider, download, upload, normal, elevated, high;
};

MetricColors themeColors(bool light)
{
    if (light)
        return {"#f4f6f9", "#465367", "#c4ccd6", "#1259a7", "#743f9c", "#17684e", "#885500", "#ad3438"};
    return {"#222831", "#c3cbd6", "#465364", "#8fc5ff", "#d8b0ff", "#8ddbb6", "#ffcf79", "#ffa5a5"};
}

MetricColors taskbarColors()
{
    HIGHCONTRASTW hc{sizeof(hc)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON))
    {
        const COLORREF fg = GetSysColor(COLOR_WINDOWTEXT);
        const QColor ink(GetRValue(fg), GetGValue(fg), GetBValue(fg));
        const COLORREF bg = GetSysColor(COLOR_WINDOW);
        return {QColor(GetRValue(bg), GetGValue(bg), GetBValue(bg)), ink, ink, ink, ink, ink, ink, ink};
    }
    const bool light = QSettings("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                 QSettings::NativeFormat).value("SystemUsesLightTheme", 0).toBool();
    return themeColors(light);
}

QColor readingColor(TaskMetric metric, double value, const MetricColors &colors)
{
    if (value < 0)
        return colors.label;
    if (metric == TaskMetric::Download)
        return colors.download;
    if (metric == TaskMetric::Upload)
        return colors.upload;
    const int percent = qRound(value);
    if (percent >= 85)
        return colors.high;
    return percent >= 60 ? colors.elevated : colors.normal;
}

constexpr int inset = 7, columnGap = 11, labelGap = 5;
struct MetricColumn
{
    QList<TaskMetric> items;
    int width = 0;
};

QList<MetricColumn> layoutColumns(const QList<TaskMetric> &metrics, const QFontMetrics &fm, bool twoRows)
{
    QList<MetricColumn> columns;
    // Reserve label and value widths once per arrangement so changing rates never shift a column.
    for (TaskMetric metric : metrics)
    {
        const bool network = isNetwork(metric);
        if (columns.isEmpty() || !twoRows || columns.last().items.size() == 2 ||
            isNetwork(columns.last().items.first()) != network)
            columns.append(MetricColumn{});
        auto &col = columns.last();
        col.items.append(metric);
        const QString label = network ? QStringLiteral("↓") : QString::fromUtf8(taskMetricOptions[size_t(metric)].label);
        const int valueWidth = network ? fm.horizontalAdvance("1024 MB/s") : fm.horizontalAdvance("100%");
        col.width = qMax(col.width, fm.horizontalAdvance(label) + labelGap + valueWidth + 2);
    }
    return columns;
}

int layoutWidth(const QList<MetricColumn> &columns)
{
    int width = 2 * inset;
    for (const auto &col : columns)
        width += col.width;
    return width + qMax(0, int(columns.size()) - 1) * columnGap;
}

void drawMetrics(QPainter &p, const QRect &frame, const QList<MetricColumn> &columns,
                 const SystemSample &sample, const MetricColors &colors)
{
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(colors.surface);
    p.drawRoundedRect(QRectF(frame).adjusted(0, 0.5, 0, -0.5), 6, 6);
    int x = frame.left() + inset;
    for (const auto &col : columns)
    {
        if (x > frame.left() + inset)
        {
            p.setPen(colors.divider);
            p.drawLine(x - columnGap / 2 - 1, frame.top() + 5, x - columnGap / 2 - 1, frame.bottom() - 5);
        }
        for (int row = 0; row < col.items.size(); ++row)
        {
            const TaskMetric metric = col.items[row];
            const double value = sampleValue(metric, sample);
            const QColor ink = readingColor(metric, value, colors);
            int top = frame.top() + row * frame.height() / int(col.items.size());
            int bottom = frame.top() + (row + 1) * frame.height() / int(col.items.size());
            const QRect cell(x, top, col.width, bottom - top);
            const bool network = isNetwork(metric);
            QString label = QString::fromUtf8(taskMetricOptions[size_t(metric)].label);
            if (network)
                label = metric == TaskMetric::Download ? "↓" : "↑";
            p.setPen(network ? ink : colors.label);
            p.drawText(cell, Qt::AlignLeft | Qt::AlignVCenter, label);
            p.setPen(ink);
            p.drawText(cell, Qt::AlignRight | Qt::AlignVCenter, displayValue(metric, value));
        }
        x += col.width + columnGap;
    }
}
}

TaskbarMetrics::TaskbarMetrics()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                       Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint)
{
    setWindowTitle("任务栏系统信息");
    setAccessibleName("任务栏系统信息");
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_QuitOnClose, false);
    QFont face("Segoe UI");
    face.setPixelSize(12);
    face.setWeight(QFont::DemiBold);
    setFont(face);
    locator.setMaxThreadCount(1);
}

TaskbarMetrics::~TaskbarMetrics()
{
    locator.waitForDone();
}

void TaskbarMetrics::setMetrics(QList<TaskMetric> items)
{
    if (metrics == items)
        return;
    metrics = std::move(items);
    if (metrics.isEmpty())
    {
        hide();
        sample = {};
    }
    else
        positionOnTaskbar();
    update();
}

void TaskbarMetrics::setSample(const SystemSample &value)
{
    sample = value;
    if (!metrics.isEmpty())
    {
        QStringList readings;
        for (TaskMetric metric : metrics)
            readings.append(QString::fromUtf8(taskMetricOptions[size_t(metric)].label) + " " +
                            displayValue(metric, sampleValue(metric, sample)));
        setAccessibleDescription(readings.join("，"));
        update();
        positionOnTaskbar();
    }
}

void TaskbarMetrics::positionOnTaskbar()
{
    if (locating)
        return;
    locating = true;
    locator.start([this] {
        const auto space = availableSpace();
        QMetaObject::invokeMethod(this, [this, space] {
            locating = false;
            if (metrics.isEmpty() || !space.bar || !IsWindow(space.bar))
            {
                hide();
                return;
            }
            const double scale = GetDpiForWindow(space.bar) / 96.;
            const int gap = qRound(4 * scale);
            const int lineHeight = fontMetrics().height();
            twoRows = space.area.height() >= qCeil((lineHeight * 2 + 2) * scale);
            const auto columns = layoutColumns(metrics, fontMetrics(), twoRows);
            const int width = qCeil(layoutWidth(columns) * scale);
            auto blocks = space.occupied;
            std::sort(blocks.begin(), blocks.end(), [](QRect a, QRect b) { return a.left() > b.left(); });
            int right = space.area.right() - gap;
            for (const QRect &block : blocks)
            {
                if (right - block.right() >= width + gap)
                    break;
                right = qMin(right, block.left() - gap);
            }
            if (right - width + 1 < space.area.left() + gap)
            {
                hide();
                return;
            }
            const bool stacked = std::any_of(columns.cbegin(), columns.cend(),
                                             [](const MetricColumn &c) { return c.items.size() == 2; });
            const int h = qMin(space.area.height(), qCeil((stacked ? qMax(36, lineHeight * 2 + 2) : lineHeight + 8) * scale));
            const int x = right - width + 1, y = space.area.top() + (space.area.height() - h) / 2;
            const HWND window = reinterpret_cast<HWND>(winId());
            if (!isVisible())
            {
                SetWindowPos(window, nullptr, x, y, width, h, SWP_NOACTIVATE | SWP_NOZORDER);
                show();
            }
            // Explorer raises its taskbar on click. Keep the strip above its owner
            // without promoting it over menus and other popups on every sample.
            const bool attach = GetWindow(window, GW_OWNER) != space.bar;
            if (attach)
                SetWindowLongPtrW(window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(space.bar));
            UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER;
            if (!attach && (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST))
                flags |= SWP_NOZORDER;
            SetWindowPos(window, HWND_TOPMOST, x, y, width, h, flags);
        }, Qt::QueuedConnection);
    });
}

void TaskbarMetrics::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    drawMetrics(p, rect(), layoutColumns(metrics, fontMetrics(), twoRows), sample, taskbarColors());
}
