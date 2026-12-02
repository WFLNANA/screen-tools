#include "taskbarmetrics.h"
#include <QPainter>
#include <QSettings>
#include <QScopeGuard>
#include <QtMath>
#include <algorithm>
#include <optional>
#include <utility>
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

QHash<HWINEVENTHOOK, TaskbarMetrics *> taskbarWatchers;

QRect visibleTaskbarArea(HWND bar)
{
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
    return area;
}

// Read Explorer's accessibility tree off the GUI thread. A cached request collects
// button bounds in one cross-process query, including centered apps and Widgets.
QList<QRect> occupiedSpace(HWND bar, const QRect &area)
{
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
    QList<QRect> result;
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
            result.append(occupied);
    }
    if (result.isEmpty())
        return {};
    RECT tray{};
    if (GetWindowRect(FindWindowExW(bar, nullptr, L"TrayNotifyWnd", nullptr), &tray))
        result.append(bounds(tray));
    return result;
}

QString rate(double bytes)
{
    const char *units[] = {"B/s", "kb/s", "MB/s", "GB/s"};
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
    QColor label, divider, download, upload, normal, elevated, high;
};

MetricColors themeColors(bool light)
{
    if (light)
        return {"#465367", "#c4ccd6", "#1259a7", "#743f9c", "#17684e", "#885500", "#ad3438"};
    return {"#c3cbd6", "#465364", "#8fc5ff", "#d8b0ff", "#8ddbb6", "#ffcf79", "#ffa5a5"};
}

MetricColors taskbarColors()
{
    HIGHCONTRASTW hc{sizeof(hc)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON))
    {
        const COLORREF fg = GetSysColor(COLOR_WINDOWTEXT);
        const QColor ink(GetRValue(fg), GetGValue(fg), GetBValue(fg));
        return {ink, ink, ink, ink, ink, ink, ink};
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
constexpr int arrowWidth = 9, meterWidth = 16, compactGap = 4;
struct MetricColumn
{
    QList<TaskMetric> items;
    int width = 0;
    bool showMeter = false;
};

bool hasStackedColumn(const QList<MetricColumn> &columns)
{
    return std::any_of(columns.cbegin(), columns.cend(), [](const MetricColumn &col) { return col.items.size() == 2; });
}

QList<MetricColumn> layoutColumns(const QList<TaskMetric> &metrics, const QFontMetrics &fm, TaskbarRows rows,
                                  bool allowMeters = true)
{
    QList<MetricColumn> columns;
    for (TaskMetric metric : metrics)
    {
        const bool network = isNetwork(metric);
        if (columns.isEmpty() || rows == TaskbarRows::Single || columns.last().items.size() == 2 ||
            (rows == TaskbarRows::Automatic && isNetwork(columns.last().items.first()) != network))
            columns.append(MetricColumn{});
        auto &col = columns.last();
        col.items.append(metric);
    }
    const bool stacked = hasStackedColumn(columns);
    for (auto &col : columns)
        for (TaskMetric metric : col.items)
        {
            const bool network = isNetwork(metric);
            const QString label = network ? QStringLiteral("↓") : QString::fromUtf8(taskMetricOptions[size_t(metric)].label);
            int width = fm.horizontalAdvance(label) + labelGap +
                        fm.horizontalAdvance(network ? "1024 MB/s" : "100%") + 2;
            if (stacked && network)
                width = arrowWidth + compactGap + fm.horizontalAdvance("1024") + 3 + fm.horizontalAdvance("MB/s") + 1;
            else if (stacked && allowMeters)
            {
                col.showMeter = true;
                width += compactGap + meterWidth;
            }
            col.width = qMax(col.width, width);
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

// Center the visible glyphs in each row. Chinese labels and Latin numerals
// have different ascenders, which is noticeable in a 16-pixel taskbar row.
void stackedReading(QPainter &p, const QRect &cell, TaskMetric metric, double value,
                    const QColor &ink, const MetricColors &colors, bool showMeter)
{
    p.save();
    const QFont valueFont = p.font();
    QFont secondary = valueFont;
    secondary.setWeight(QFont::Normal);
    const QFontMetrics fm(valueFont, p.device());
    const qreal mid = cell.top() + cell.height() / 2.;
    const int baseline = qRound(mid - QRectF(fm.tightBoundingRect("08")).center().y());
    const QString reading = displayValue(metric, value);
    if (isNetwork(metric))
    {
        const qreal x = cell.left() + arrowWidth / 2.;
        const int sign = metric == TaskMetric::Download ? 1 : -1;
        const qreal radius = qMin(3.5, cell.height() / 3.);
        const QPointF tip(x, mid + sign * radius);
        p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(x, mid - sign * radius), tip);
        p.drawPolyline(QPolygonF{tip + QPointF(-radius * .8, -sign * radius * .8), tip,
                                 tip + QPointF(radius * .8, -sign * radius * .8)});
        const int numberEnd = cell.left() + arrowWidth + compactGap + fm.horizontalAdvance("1024");
        const QString number = reading.section(' ', 0, 0);
        p.drawText(numberEnd - fm.horizontalAdvance(number), baseline, number);
        p.setPen(colors.label);
        p.setFont(secondary);
        p.drawText(numberEnd + 3, baseline, reading.section(' ', 1));
    }
    else
    {
        const QString label = QString::fromUtf8(taskMetricOptions[size_t(metric)].label);
        p.setFont(secondary);
        p.setPen(colors.label);
        const int labelBaseline = qRound(mid - QRectF(p.fontMetrics().tightBoundingRect(label)).center().y());
        p.drawText(cell.left(), labelBaseline, label);
        const int meterX = cell.right() + 1 - meterWidth;
        p.setFont(valueFont);
        p.setPen(ink);
        const int numberEnd = showMeter ? meterX - compactGap : cell.right() + 1;
        p.drawText(numberEnd - fm.horizontalAdvance(reading), baseline, reading);
        if (showMeter && value >= 0)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(colors.divider);
            const QRectF track(meterX, mid - 1.5, meterWidth, 3);
            p.drawRoundedRect(track, 1.5, 1.5);
            const qreal length = meterWidth * qBound(0., value, 100.) / 100.;
            if (length > 0)
            {
                p.setBrush(ink);
                p.drawRoundedRect(QRectF(track.topLeft(), QSizeF(length, 3)), qMin(1.5, length / 2), 1.5);
            }
        }
    }
    p.restore();
}

void drawMetrics(QPainter &p, const QRect &frame, const QList<MetricColumn> &columns,
                 const SystemSample &sample, const MetricColors &colors)
{
    p.setRenderHint(QPainter::Antialiasing);
    int x = frame.left() + inset;
    const bool stacked = hasStackedColumn(columns);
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
            if (stacked)
            {
                stackedReading(p, cell, metric, value, ink, colors, col.showMeter);
                continue;
            }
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
    layoutRefresh.setInterval(8000);
    layoutChanged.setSingleShot(true);
    connect(&layoutRefresh, &QTimer::timeout, this, &TaskbarMetrics::positionOnTaskbar);
    connect(&layoutChanged, &QTimer::timeout, this, &TaskbarMetrics::positionOnTaskbar);
}

TaskbarMetrics::~TaskbarMetrics()
{
    watchTaskbar(nullptr);
    locator.waitForDone();
}

void TaskbarMetrics::setMetrics(QList<TaskMetric> items, TaskbarRows rows, TaskbarPosition position)
{
    if (metrics == items && rowPreference == rows && positionPreference == position)
        return;
    metrics = std::move(items);
    rowPreference = rows;
    positionPreference = position;
    ++layoutGeneration;
    if (metrics.isEmpty())
    {
        layoutRefresh.stop();
        layoutChanged.stop();
        watchTaskbar(nullptr);
        taskbarArea = {};
        taskbarDpi = 0;
        locateAgain = false;
        hide();
        sample = {};
    }
    else
    {
        if (!layoutRefresh.isActive())
            layoutRefresh.start();
        positionOnTaskbar();
    }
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
        if (readTaskbarFrame())
            positionOnTaskbar();
        if (isVisible())
            update();
    }
}

void CALLBACK TaskbarMetrics::taskbarEvent(HWINEVENTHOOK hook, DWORD event, HWND window, LONG, LONG, DWORD, DWORD)
{
    switch (event)
    {
    case EVENT_OBJECT_CREATE:
    case EVENT_OBJECT_DESTROY:
    case EVENT_OBJECT_SHOW:
    case EVENT_OBJECT_HIDE:
    case EVENT_OBJECT_REORDER:
    case EVENT_OBJECT_LOCATIONCHANGE:
        if (auto *self = taskbarWatchers.value(hook); self && window &&
            (window == self->taskbar || GetAncestor(window, GA_ROOT) == self->taskbar))
            self->layoutChanged.start(180);
        break;
    }
}

void TaskbarMetrics::watchTaskbar(HWND window)
{
    if (taskbarHook)
    {
        taskbarWatchers.remove(taskbarHook);
        UnhookWinEvent(taskbarHook);
        taskbarHook = nullptr;
    }
    taskbar = window;
    DWORD process = 0;
    if (window && GetWindowThreadProcessId(window, &process))
    {
        taskbarHook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, taskbarEvent,
                                      process, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (taskbarHook)
            taskbarWatchers.insert(taskbarHook, this);
    }
}

bool TaskbarMetrics::readTaskbarFrame()
{
    const HWND window = taskbar && IsWindow(taskbar) ? taskbar : FindWindowW(L"Shell_TrayWnd", nullptr);
    const QRect area = visibleTaskbarArea(window);
    const UINT dpi = area.isEmpty() ? 0 : GetDpiForWindow(window);
    if (window == taskbar && area == taskbarArea && dpi == taskbarDpi)
        return false;
    if (window != taskbar)
        watchTaskbar(window);
    taskbarArea = area;
    taskbarDpi = dpi;
    ++layoutGeneration;
    if (taskbarArea.isEmpty())
        hide();
    return true;
}

void TaskbarMetrics::positionOnTaskbar()
{
    if (metrics.isEmpty())
        return;
    readTaskbarFrame();
    if (taskbarArea.isEmpty())
        return;
    layoutChanged.stop();
    if (locating)
    {
        locateAgain = true;
        return;
    }
    locating = true;
    locator.start([this, bar = taskbar, area = taskbarArea, generation = layoutGeneration] {
        auto occupied = occupiedSpace(bar, area);
        QMetaObject::invokeMethod(this, [this, occupied = std::move(occupied), generation]() mutable {
            locating = false;
            if (metrics.isEmpty())
                return;
            readTaskbarFrame();
            if (generation == layoutGeneration)
                applyLayout(std::move(occupied));
            if (std::exchange(locateAgain, false) || generation != layoutGeneration)
                positionOnTaskbar();
        }, Qt::QueuedConnection);
    });
}

void TaskbarMetrics::applyLayout(QList<QRect> blocks)
{
    if (blocks.isEmpty())
    {
        hide();
        layoutChanged.start(1000);
        return;
    }
    const double scale = taskbarDpi ? taskbarDpi / 96. : 1.;
    const int gap = qRound(4 * scale);
    const int availableHeight = qFloor(taskbarArea.height() / scale);
    layoutRows = rowPreference;
    displayFont = font();
    if (rowPreference == TaskbarRows::Automatic && availableHeight < fontMetrics().height() * 2 + 2)
        layoutRows = TaskbarRows::Single;
    if (layoutRows != TaskbarRows::Single)
        displayFont.setFamilies({"Segoe UI", "Microsoft YaHei UI"});
    if (layoutRows == TaskbarRows::Double && metrics.size() > 1)
    {
        // Compact taskbars can still fit two lines with a smaller type size.
        while (displayFont.pixelSize() > 1 && QFontMetrics(displayFont, this).height() * 2 > availableHeight)
            displayFont.setPixelSize(displayFont.pixelSize() - 1);
    }
    const QFontMetrics fm(displayFont, this);
    const int lineHeight = fm.height();
    const bool fromLeft = positionPreference == TaskbarPosition::Left;
    std::sort(blocks.begin(), blocks.end(), [fromLeft](QRect a, QRect b) {
        return fromLeft ? a.left() < b.left() : a.right() > b.right();
    });
    auto findSlot = [&](int width) -> std::optional<int> {
        if (fromLeft)
        {
            int left = taskbarArea.left() + gap;
            for (const QRect &block : blocks)
            {
                if (block.left() - left >= width + gap)
                    break;
                left = qMax(left, block.right() + gap);
            }
            if (left + width - 1 <= taskbarArea.right() - gap)
                return left;
            return std::nullopt;
        }
        // Default and explicit right placement both use Explorer's rightmost free space.
        int right = taskbarArea.right() - gap;
        for (const QRect &block : blocks)
        {
            if (right - block.right() >= width + gap)
                break;
            right = qMin(right, block.left() - gap);
        }
        const int left = right - width + 1;
        if (left >= taskbarArea.left() + gap)
            return left;
        return std::nullopt;
    };
    allowMeters = true;
    auto columns = layoutColumns(metrics, fm, layoutRows);
    int width = qCeil(layoutWidth(columns) * scale);
    auto x = findSlot(width);
    const bool stacked = hasStackedColumn(columns);
    if (stacked && !x)
    {
        allowMeters = false;
        columns = layoutColumns(metrics, fm, layoutRows, allowMeters);
        width = qCeil(layoutWidth(columns) * scale);
        x = findSlot(width);
    }
    if (!x)
    {
        hide();
        return;
    }
    const int h = qMin(taskbarArea.height(), qCeil((stacked ? qMax(36, lineHeight * 2 + 2) : lineHeight + 8) * scale));
    const int y = taskbarArea.top() + (taskbarArea.height() - h) / 2;
    const QRect target(*x, y, width, h);
    const HWND window = reinterpret_cast<HWND>(winId());
    if (!isVisible())
    {
        SetWindowPos(window, nullptr, *x, y, width, h, SWP_NOACTIVATE | SWP_NOZORDER);
        show();
    }
    // Explorer raises its taskbar on click. Keep the strip above its owner
    // without promoting it over menus and other popups on every sample.
    const bool attach = GetWindow(window, GW_OWNER) != taskbar;
    if (attach)
        SetWindowLongPtrW(window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(taskbar));
    const bool topmost = GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST;
    RECT current{};
    if (attach || !topmost || !GetWindowRect(window, &current) || bounds(current) != target)
        SetWindowPos(window, HWND_TOPMOST, *x, y, width, h,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER | (!attach && topmost ? SWP_NOZORDER : 0));
    update();
}

void TaskbarMetrics::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    // Erase previous glyphs to zero alpha as the readings change.
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setFont(displayFont);
    drawMetrics(p, rect(), layoutColumns(metrics, p.fontMetrics(), layoutRows, allowMeters), sample, taskbarColors());
}
