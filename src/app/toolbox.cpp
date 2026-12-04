#include "toolbox.h"
#include "alarm.h"
#include "capture/capture.h"
#include "ui/notification.h"
#include "ui/panelstyle.h"
#include <QtGui/qscreen_platform.h>
#include <QtMath>
#include <algorithm>
#include <array>
#include <iterator>
#include <stdexcept>
#include <vector>
#include <windows.h>
#include <dwmapi.h>

namespace
{
using PanelStyle::Glyph;
using PanelStyle::Notification;
using Tool = Toolbox::Tool;

HWND handleOf(const DesktopWindow &window)
{
    return reinterpret_cast<HWND>(window.handle);
}

const DesktopWindow *windowAt(const DesktopFrame &frame, QPoint point)
{
    const auto it = std::find_if(frame.windows.cbegin(), frame.windows.cend(),
                                 [point](const DesktopWindow &window) { return window.bounds.contains(point); });
    return it == frame.windows.cend() ? nullptr : &*it;
}

bool topmost(HWND window)
{
    return GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST;
}

bool applicationWindow(const DesktopWindow *window)
{
    return window && window->process != GetCurrentProcessId() && !GetWindow(handleOf(*window), GW_OWNER);
}

constexpr UINT keepGeometry = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;

bool setTopmost(HWND window, bool enabled)
{
    return !IsHungAppWindow(window) &&
           SetWindowPos(window, enabled ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, keepGeometry);
}

QString titleOf(HWND window)
{
    wchar_t title[512]{};
    const int length = GetWindowTextW(window, title, int(std::size(title)));
    return length ? QString::fromWCharArray(title, length) : QStringLiteral("无标题窗口");
}

QRect asRect(const RECT &rect)
{
    return {rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top};
}

QString hexValue(QColor color)
{
    return color.name().toUpper();
}

QPixmap pinArtwork(int size, qreal scale, QColor ink)
{
    QPixmap image(qCeil(size * scale), qCeil(size * scale));
    image.setDevicePixelRatio(scale);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    const QRect bounds(2, 2, size - 4, size - 4);
    const auto edge = PanelStyle::icon(Glyph::Pin, false, Qt::white);
    for (const auto offset : {QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1)})
        edge.paint(&painter, bounds.translated(offset));
    PanelStyle::icon(Glyph::Pin, false, ink).paint(&painter, bounds);
    painter.end();
    return image;
}

class PickerView;

struct Picker
{
    Picker(const DesktopFrame &desktop, Tool selectedTool);

    const DesktopFrame &frame;
    Tool tool;
    QPoint pointer;
    std::optional<QPoint> choice;
    QEventLoop loop;
    std::vector<std::unique_ptr<PickerView>> views;
    bool finished = false;

    QString windowHint() const
    {
        const auto *target = windowAt(frame, pointer);
        if (!applicationWindow(target))
            return QStringLiteral("请选择其它应用的主窗口 · Esc 取消");
        if (topmost(handleOf(*target)))
            return QStringLiteral("请选择尚未置顶的窗口");
        return QStringLiteral("单击或 Enter 置顶 · Esc 取消");
    }

    void pointAt(QPoint point);
    void finish(bool confirm);
    std::optional<QPoint> exec();
};

class PickerView final : public QWidget
{
    Picker &picker;
    MonitorTile tile;

    QPoint physical(QPointF point) const
    {
        POINT cursor{};
        if (GetPhysicalCursorPos(&cursor))
        {
            const QPoint position(cursor.x, cursor.y);
            const auto &monitors = picker.frame.monitors;
            if (std::any_of(monitors.cbegin(), monitors.cend(), [position](const MonitorTile &monitor) {
                    return monitor.physical.contains(position);
                }))
                return position;
        }
        return tile.physical.topLeft() +
               QPoint(qBound(0, int(point.x() * tile.physical.width() / width()), tile.physical.width() - 1),
                      qBound(0, int(point.y() * tile.physical.height() / height()), tile.physical.height() - 1));
    }

    QRectF local(QRect area) const
    {
        area.translate(-tile.physical.topLeft());
        const qreal x = qreal(width()) / tile.physical.width();
        const qreal y = qreal(height()) / tile.physical.height();
        return {area.x() * x, area.y() * y, area.width() * x, area.height() * y};
    }

    void paintPreview(QPainter &painter) const
    {
        const QRectF cursor = local({picker.pointer, QSize(1, 1)});
        const bool color = picker.tool == Tool::PickColor;
        const int w = color ? 196 : qMin(width() - 12, 260);
        const int h = color ? 94 : 36;
        const int x = qBound(6, qRound(cursor.x()) + 18, qMax(6, width() - w - 6));
        const int y = qBound(6, qRound(cursor.y()) + (cursor.y() + h + 24 < height() ? 18 : -h - 16),
                             qMax(6, height() - h - 6));
        const QRect box(x, y, w, h);
        painter.setRenderHint(QPainter::Antialiasing);
        if (!color)
        {
            painter.setPen(palette().color(QPalette::Mid));
            painter.setBrush(palette().color(QPalette::Base));
            painter.drawRoundedRect(box, 8, 8);
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(box.adjusted(8, 0, -8, 0), Qt::AlignCenter, picker.windowHint());
            return;
        }
        PanelStyle::paintFloatingSurface(painter, box, 12);
        const QPoint sample = picker.pointer - picker.frame.bounds.topLeft();
        const QRect grid(x + 12, y + 12, 70, 70);
        painter.save();
        QPainterPath mask;
        mask.addRoundedRect(grid, 8, 8);
        painter.setClipPath(mask);
        painter.fillRect(grid, palette().color(QPalette::AlternateBase));
        for (int row = -3; row <= 3; ++row)
            for (int col = -3; col <= 3; ++col)
            {
                const QPoint desktop = picker.pointer + QPoint(col, row);
                if (tile.physical.contains(desktop))
                    painter.fillRect(QRect(grid.x() + (col + 3) * 10, grid.y() + (row + 3) * 10, 10, 10),
                                     picker.frame.image.pixelColor(sample + QPoint(col, row)));
            }
        painter.restore();
        const QPointF center = QRectF(grid).center();
        const QLineF crosshair[] = {QLineF(center + QPointF(-11, 0), center + QPointF(-6, 0)),
                                    QLineF(center + QPointF(6, 0), center + QPointF(11, 0)),
                                    QLineF(center + QPointF(0, -11), center + QPointF(0, -6)),
                                    QLineF(center + QPointF(0, 6), center + QPointF(0, 11))};
        for (const auto &pen : {QPen(Qt::black, 3, Qt::SolidLine, Qt::RoundCap),
                               QPen(Qt::white, 1, Qt::SolidLine, Qt::RoundCap)})
        {
            painter.setPen(pen);
            painter.drawLines(crosshair, 4);
        }
        painter.save();
        auto valueFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        valueFont.setPointSizeF(font().pointSizeF());
        valueFont.setWeight(QFont::DemiBold);
        painter.setFont(valueFont);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRect(x + 94, y + 11, 92, 22), Qt::AlignLeft | Qt::AlignVCenter,
                         hexValue(picker.frame.image.pixelColor(sample)));
        painter.restore();
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(QRect(x + 94, y + 38, 92, 44), Qt::AlignTop, QStringLiteral("单击复制\nEsc 取消"));
    }

  public:
    PickerView(Picker &selection, MonitorTile monitor)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
          picker(selection), tile(monitor)
    {
        setScreen(tile.screen);
        setGeometry(tile.screen->geometry());
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        if (picker.tool == Tool::PickColor)
            setCursor(Qt::CrossCursor);
        setAccessibleName(picker.tool == Tool::PickColor ? "拾取屏幕颜色" : "选择要置顶的窗口");
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const QRect source = tile.physical.translated(-picker.frame.bounds.topLeft());
        painter.drawImage(rect(), picker.frame.image, source);
        if (picker.tool == Tool::PinWindow)
        {
            const auto *target = windowAt(picker.frame, picker.pointer);
            if (applicationWindow(target))
            {
                const QRectF frame = local(target->bounds);
                QRegion others(rect());
                others -= frame.toAlignedRect();
                painter.setClipRegion(others);
                painter.fillRect(rect(), selectionShade);
                painter.setClipping(false);
                painter.setPen(QPen(palette().color(QPalette::Link), 2));
                painter.drawRect(frame.adjusted(1, 1, -1, -1));
            }
        }
        if (tile.physical.contains(picker.pointer))
            paintPreview(painter);
    }

    void mouseMoveEvent(QMouseEvent *event) override { picker.pointAt(physical(event->position())); }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        picker.pointAt(physical(event->position()));
        if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)
            picker.finish(event->button() == Qt::LeftButton);
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape)
            picker.finish(false);
        else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
            picker.finish(true);
        else
            QWidget::keyPressEvent(event);
    }
    void closeEvent(QCloseEvent *event) override
    {
        picker.finish(false);
        event->accept();
    }
};

Picker::Picker(const DesktopFrame &desktop, Tool selectedTool) : frame(desktop), tool(selectedTool) {}

void Picker::pointAt(QPoint point)
{
    if (pointer == point)
        return;
    pointer = point;
    for (const auto &view : views)
        view->update();
}

void Picker::finish(bool confirm)
{
    if (finished)
        return;
    if (confirm && tool == Tool::PinWindow)
    {
        const auto *target = windowAt(frame, pointer);
        if (!applicationWindow(target) || topmost(handleOf(*target)))
            return;
    }
    if (confirm)
        choice = pointer;
    finished = true;
    loop.quit();
}

std::optional<QPoint> Picker::exec()
{
    if (frame.monitors.isEmpty())
        return {};
    QPoint initial = frame.monitors.first().physical.center();
    POINT cursor{};
    GetPhysicalCursorPos(&cursor);
    PickerView *active = nullptr;
    QObject guard;
    for (const auto &tile : frame.monitors)
    {
        auto &view = views.emplace_back(std::make_unique<PickerView>(*this, tile));
        if (tile.physical.contains(cursor.x, cursor.y))
        {
            active = view.get();
            initial = {cursor.x, cursor.y};
        }
        QObject::connect(tile.screen, &QScreen::geometryChanged, &guard, [this] { finish(false); });
        QObject::connect(tile.screen, &QScreen::logicalDotsPerInchChanged, &guard, [this] { finish(false); });
    }
    pointer = initial;
    QObject::connect(qApp, &QGuiApplication::screenAdded, &guard, [this] { finish(false); });
    QObject::connect(qApp, &QGuiApplication::screenRemoved, &guard, [this] { finish(false); });
    if (!active)
        active = views.front().get();
    const bool pinning = tool == Tool::PinWindow;
    if (pinning)
        QApplication::setOverrideCursor(QCursor(pinArtwork(32, active->screen()->devicePixelRatio(),
                                                           PanelStyle::tokens().overlayBadge),
                                                16, 27));
    const auto restoreCursor = qScopeGuard([pinning] {
        if (pinning)
            QApplication::restoreOverrideCursor();
    });
    for (const auto &view : views)
        view->showFullScreen();
    active->activateWindow();
    active->setFocus();
    if (!finished)
        loop.exec();
    views.clear();
    return choice;
}

constexpr wchar_t pinProperty[] = L"JianAssistant.PinnedWindow.0AC88079";
constexpr int markerSize = 28;

class PinMarker final : public QPushButton
{
    QPixmap artwork;

  protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto scale = devicePixelRatioF();
        if (artwork.isNull() || artwork.devicePixelRatio() != scale)
            artwork = pinArtwork(22, scale, PanelStyle::tokens().overlayBadge);
        QPainter painter(this);
        // A nearly transparent hit surface keeps the space around the glyph clickable on Windows.
        painter.fillRect(rect(), QColor(0, 0, 0, 1));
        const int size = isDown() ? 20 : 22;
        painter.drawPixmap(QRect((width() - size) / 2, (height() - size) / 2, size, size), artwork);
    }
};

struct PinnedWindow
{
    HWND target;
    QString title;
    std::unique_ptr<PinMarker> marker;
    QPixmap appIcon;
    HWND propertyToken = nullptr;

    HWND markerHandle() const { return reinterpret_cast<HWND>(marker->winId()); }
    bool exists() const { return propertyToken && GetPropW(target, pinProperty) == propertyToken; }
};

QPoint markerPosition(HWND window, const QRect &visible, const QRect &outer, int size)
{
    const int pad = qMax(4, size / 5);
    RECT buttons{};
    const bool nativeCaption = SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CAPTION_BUTTON_BOUNDS,
                                                               &buttons, sizeof(buttons))) &&
                               buttons.left < buttons.right && buttons.top < buttons.bottom;
    int x = visible.right() - size - 5 * size;
    int y = visible.top() + pad;
    if (nativeCaption)
    {
        const QRect controls = asRect(buttons).translated(outer.topLeft());
        const int left = controls.left() - size - pad;
        const int right = controls.right() + pad;
        if (left >= visible.left() || right + size <= visible.right() + 1)
        {
            x = left >= visible.left() ? left : right;
            y = controls.center().y() - size / 2;
        }
        else
        {
            x = visible.right() - size - pad + 1;
            y = controls.bottom() + pad;
        }
    }
    return {qBound(visible.left(), x, visible.right() - size + 1),
            qBound(visible.top(), y, visible.bottom() - size + 1)};
}

int physicalMarkerSize(HMONITOR monitor)
{
    for (const auto *screen : QGuiApplication::screens())
    {
        const auto *native = screen->nativeInterface<QNativeInterface::QWindowsScreen>();
        if (native && native->handle() == monitor)
            return qRound(markerSize * screen->devicePixelRatio());
    }
    return markerSize;
}

void positionMarker(PinnedWindow &pin)
{
    const HWND target = pin.target;
    const HMONITOR display = MonitorFromWindow(target, MONITOR_DEFAULTTONULL);
    RECT visible{}, outer{};
    MONITORINFO monitor{sizeof(monitor)};
    DWORD cloaked = 0;
    if (!IsWindowVisible(target) || IsIconic(target) ||
        (SUCCEEDED(DwmGetWindowAttribute(target, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) ||
        !GetWindowRect(target, &outer) ||
        !GetMonitorInfoW(display, &monitor))
    {
        pin.marker->hide();
        return;
    }
    if (FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))))
        visible = outer;
    const QRect frame = asRect(visible).intersected(asRect(monitor.rcMonitor));
    const int size = physicalMarkerSize(display);
    if (frame.width() < size || frame.height() < size)
    {
        pin.marker->hide();
        return;
    }
    const QPoint point = markerPosition(target, frame, asRect(outer), size);
    const HWND marker = pin.markerHandle();
    if (!pin.marker->isVisible())
        pin.marker->show();
    // Follow the target in the topmost stack so a higher window can also cover its marker.
    const HWND above = GetWindow(target, GW_HWNDPREV);
    const bool ordered = above == marker;
    RECT current{};
    GetWindowRect(marker, &current);
    if (ordered && asRect(current) == QRect(point, QSize(size, size)))
        return;
    const HWND after = above && topmost(above) ? above : HWND_TOPMOST;
    SetWindowPos(marker, ordered ? nullptr : after, point.x(), point.y(), size, size,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER | (ordered ? SWP_NOZORDER : 0));
}

QLabel *label(const QString &text, const QString &style = {})
{
    auto *result = new QLabel(text);
    result->setTextFormat(Qt::PlainText);
    result->setObjectName(style);
    return result;
}

class WindowTitle final : public QLabel
{
    QString title;

  public:
    explicit WindowTitle(const QString &fullTitle) : title(fullTitle)
    {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setAccessibleName(title);
        setToolTip(title);
        setProperty("deskAllowTooltip", true);
        setText(title);
    }

  protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        setText(fontMetrics().elidedText(title, Qt::ElideRight, width()));
    }
};

QPixmap appIcon(HWND window)
{
    DWORD_PTR icon = 0;
    SendMessageTimeoutW(window, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 45, &icon);
    if (!icon)
        icon = GetClassLongPtrW(window, GCLP_HICONSM);
    if (!icon)
        icon = GetClassLongPtrW(window, GCLP_HICON);
    return icon ? QPixmap::fromImage(QImage::fromHICON(reinterpret_cast<HICON>(icon))) : QPixmap{};
}

constexpr int recentColorLimit = 12;
constexpr auto historyKey = "toolbox/recentColors";

class ColorSwatch final : public QPushButton
{
    QColor color;
    QString hex;

  public:
    static constexpr int tileWidth = 48;
    static constexpr int tileHeight = 46;

    ColorSwatch()
    {
        setObjectName("toolboxColorSwatch");
        setCursor(Qt::PointingHandCursor);
        setProperty("deskAllowTooltip", true);
        setProperty("deskHoverDelegated", true);
    }

    void showColor(QColor sample)
    {
        color = sample;
        hex = hexValue(color);
        setAccessibleName(QStringLiteral("查看 %1 的色值").arg(hex));
        setToolTip(hex);
        show();
        update();
    }

    QColor sample() const { return color; }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto &theme = PanelStyle::tokens();
        const auto bounds = QRectF(rect()).adjusted(1, 1, -1, -1);
        if (underMouse() || isDown() || hasFocus())
        {
            painter.setBrush(isDown() ? theme.controlPressed : theme.controlHover);
            painter.setPen(hasFocus() ? QPen(theme.link, 1.5) : QPen(Qt::NoPen));
            painter.drawRoundedRect(bounds, theme.radiusControl, theme.radiusControl);
        }

        QColor border = theme.text;
        border.setAlpha(80);
        const QRectF chip(4, 4, width() - 8, 23);
        painter.setPen(QPen(border, 1));
        painter.setBrush(color);
        painter.drawRoundedRect(chip, 5, 5);

        QFont codeFont("Consolas");
        codeFont.setPixelSize(11);
        painter.setFont(codeFont);
        painter.setPen(theme.text);
        painter.drawText(QRect(0, 28, width(), height() - 29), Qt::AlignCenter, hex);
    }
};

class ColorHistory final : public QWidget
{
    QList<ColorSwatch *> swatches;
    int count = 0;

    void arrange()
    {
        constexpr int gap = PanelStyle::controlGap;
        const int available = qMax(1, (width() + gap) / (ColorSwatch::tileWidth + gap));
        const int rows = (count + available - 1) / available;
        const int columns = rows ? (count + rows - 1) / rows : 1;
        const int tileWidth = qBound(ColorSwatch::tileWidth, (width() - (columns - 1) * gap) / columns, 76);
        const int height = rows * ColorSwatch::tileHeight + qMax(0, rows - 1) * gap;
        if (minimumHeight() != height)
            setFixedHeight(height);

        // Distribute tiles across the required rows so a nearly empty last row does not stand alone.
        int index = 0;
        for (int row = 0; row < rows; ++row)
        {
            const int tiles = count / rows + (row < count % rows ? 1 : 0);
            for (int column = 0; column < tiles; ++column)
                swatches[index++]->setGeometry(column * (tileWidth + gap), row * (ColorSwatch::tileHeight + gap),
                                               tileWidth, ColorSwatch::tileHeight);
        }
    }

  public:
    ColorHistory()
    {
        setObjectName("toolboxColorHistory");
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumWidth(ColorSwatch::tileWidth);
        setFixedHeight(0);
    }

    void append(ColorSwatch *swatch)
    {
        swatch->setParent(this);
        swatch->hide();
        swatches.append(swatch);
    }

    void setCount(int visible)
    {
        count = visible;
        arrange();
    }

  protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        arrange();
    }
};

QVBoxLayout *utilityCard(QBoxLayout &row, QLabel &icon, const QString &title,
                         const QString &detail, QPushButton &action, const QString &history)
{
    auto *card = PanelStyle::surfaceCard();
    row.addWidget(card, 1);
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(PanelStyle::cardInset, PanelStyle::cardInset,
                               PanelStyle::cardInset, PanelStyle::cardInset);
    layout->setSpacing(PanelStyle::cardGap);
    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    icon.setFixedSize(36, 36);
    header->addWidget(&icon);
    auto *words = new QVBoxLayout;
    words->setSpacing(2);
    words->addWidget(label(title, "cardName"));
    auto *description = label(detail, "muted");
    description->setWordWrap(true);
    words->addWidget(description);
    header->addLayout(words, 1);
    action.setCursor(Qt::PointingHandCursor);
    action.setProperty("toolboxAction", true);
    header->addWidget(&action, 0, Qt::AlignVCenter);
    layout->addLayout(header);

    auto *records = new QFrame;
    records->setObjectName("toolboxRecords");
    auto *historyLayout = new QVBoxLayout(records);
    historyLayout->setContentsMargins(10, 8, 10, 8);
    historyLayout->setSpacing(PanelStyle::textGap);
    historyLayout->addWidget(label(history, "toolboxRecordsTitle"));
    layout->addWidget(records, 1);

    auto *body = new QVBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(PanelStyle::textGap);
    historyLayout->addLayout(body, 1);
    return body;
}
} // namespace

struct Toolbox::State
{
    State(Toolbox &owner, QVBoxLayout *page, QSettings &settings, Notification &notifications,
          const std::function<void(Tool)> &launch)
        : owner(owner), settings(settings), notifications(notifications), alarms(*page, settings, &owner)
    {
        page->addSpacing(PanelStyle::textGap);
        page->addWidget(label("桌面工具", "section"));
        auto *tools = PanelStyle::adaptiveRow(*page, 590);
        auto *pick = new QPushButton("拾取颜色");
        pinList = utilityCard(*tools, *pinIcon, "窗口置顶", "所选窗口保持在前面", *pinButton, "已置顶窗口");
        colorList = utilityCard(*tools, *colorIcon, "颜色拾取", "拾取像素并复制色值", *pick, "最近拾取");
        QObject::connect(pinButton, &QPushButton::clicked, &owner, [launch] { launch(Tool::PinWindow); });
        QObject::connect(pick, &QPushButton::clicked, &owner, [launch] { launch(Tool::PickColor); });
        refreshIcons();

        emptyPins = label("暂无置顶窗口", "muted");
        emptyPins->setAlignment(Qt::AlignCenter);
        emptyPins->setMinimumHeight(ColorSwatch::tileHeight);
        pinList->addWidget(emptyPins, 1);
        emptyColor = label("暂无拾取记录", "muted");
        emptyColor->setAlignment(Qt::AlignCenter);
        emptyColor->setMinimumHeight(ColorSwatch::tileHeight);
        colorList->addWidget(emptyColor, 1);
        auto *history = new ColorHistory;
        colorList->addWidget(history);
        for (int i = 0; i < recentColorLimit; ++i)
        {
            auto *swatch = new ColorSwatch;
            swatches[i] = swatch;
            history->append(swatch);
            QObject::connect(swatch, &QPushButton::clicked, &owner, [this, swatch] { openColorFormats(*swatch); });
        }
        colorHistory = history;
        const auto stored = settings.value(historyKey).toStringList();
        for (const auto &hex : stored)
        {
            const QColor color(hex);
            if (color.isValid() && !recentColors.contains(color.rgb()))
                recentColors.append(color.rgb());
            if (recentColors.size() == recentColorLimit)
                break;
        }
        refreshColors();
        page->addStretch();
        QObject::connect(&track, &QTimer::timeout, &owner, [this] { updatePins(); });
    }

    ~State() { releasePins(); }

    void releasePins()
    {
        for (const auto &pin : pins)
            if (pin.exists())
            {
                if (topmost(pin.target) && !setTopmost(pin.target, false))
                    SetWindowPos(pin.target, HWND_NOTOPMOST, 0, 0, 0, 0, keepGeometry | SWP_ASYNCWINDOWPOS);
                RemovePropW(pin.target, pinProperty);
            }
        pins.clear();
        track.stop();
    }

    Toolbox &owner;
    QSettings &settings;
    Notification &notifications;
    AlarmPanel alarms;
    QTimer track;
    std::vector<PinnedWindow> pins;
    QList<QWidget *> rows;
    QVBoxLayout *pinList, *colorList;
    QPushButton *pinButton = new QPushButton("选择窗口");
    QLabel *pinIcon = new QLabel, *colorIcon = new QLabel;
    QLabel *emptyPins, *emptyColor;
    ColorHistory *colorHistory;
    QList<QRgb> recentColors;
    std::array<ColorSwatch *, recentColorLimit> swatches;
    Picker *picker = nullptr;

    void refreshIcons()
    {
        for (const auto &[glyph, icon] : {std::pair{Glyph::Pin, pinIcon}, std::pair{Glyph::Pipette, colorIcon}})
            icon->setPixmap(PanelStyle::icon(glyph, true).pixmap(icon->size(), icon->devicePixelRatioF()));
    }

    void showError(const QString &message)
    {
        notifications.showMessage(message, Notification::Tone::Warning);
    }

    void rebuildList()
    {
        for (auto *row : rows)
        {
            pinList->removeWidget(row);
            row->hide();
            row->deleteLater();
        }
        rows.clear();
        emptyPins->setVisible(pins.empty());
        pinList->setAlignment(pins.empty() ? Qt::Alignment{} : Qt::AlignTop);
        for (const auto &pin : pins)
        {
            auto *row = new QFrame;
            row->setObjectName("pinnedWindowRow");
            auto *line = new QHBoxLayout(row);
            line->setContentsMargins(8, 4, 4, 4);
            line->setSpacing(8);
            auto *icon = new QLabel;
            icon->setFixedSize(20, 20);
            icon->setAlignment(Qt::AlignCenter);
            icon->setPixmap(pin.appIcon.isNull() ? PanelStyle::icon(Glyph::Panel).pixmap(18, 18)
                                                 : pin.appIcon.scaled(18, 18, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            line->addWidget(icon);
            line->addWidget(new WindowTitle(pin.title), 1);
            auto *remove = new QToolButton;
            remove->setObjectName("unpinWindow");
            remove->setIcon(PanelStyle::icon(Glyph::Close, false, qApp->palette().color(QPalette::ButtonText)));
            remove->setIconSize({14, 14});
            remove->setFixedSize(30, 30);
            remove->setFocusPolicy(Qt::StrongFocus);
            remove->setAccessibleName("取消置顶 " + pin.title);
            remove->setToolTip("取消置顶");
            remove->setProperty("deskAllowTooltip", true);
            remove->setCursor(Qt::PointingHandCursor);
            line->addWidget(remove);
            pinList->addWidget(row);
            rows.append(row);
            QObject::connect(remove, &QToolButton::clicked, &owner, [this, index = rows.size() - 1, id = pin.target] {
                if (!unpin(id) || !pinButton->isVisible())
                    return;
                auto *next = rows.empty() ? nullptr
                    : rows.at(qMin(index, rows.size() - 1))->findChild<QToolButton *>();
                (next ? static_cast<QWidget *>(next) : pinButton)->setFocus();
            });
        }
        if (pins.empty())
            track.stop();
    }

    void updatePins()
    {
        const auto stale = std::remove_if(pins.begin(), pins.end(), [](const PinnedWindow &pin) {
            if (!pin.exists())
                return true;
            if (topmost(pin.target))
                return false;
            RemovePropW(pin.target, pinProperty);
            return true;
        });
        if (stale != pins.end())
        {
            pins.erase(stale, pins.end());
            rebuildList();
        }
        if (!picker)
            for (auto &pin : pins)
                positionMarker(pin);
    }

    bool pin(const DesktopWindow &window)
    {
        const HWND target = handleOf(window);
        DWORD process = 0;
        if (GetWindowThreadProcessId(target, &process) != window.thread || process != window.process ||
            !applicationWindow(&window) || !IsWindowVisible(target) || IsIconic(target) || topmost(target))
        {
            showError("窗口状态已变化，请重新选择。");
            return false;
        }
        PinnedWindow entry{target, titleOf(target), std::make_unique<PinMarker>(), appIcon(target)};
        auto *marker = entry.marker.get();
        marker->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                               Qt::WindowDoesNotAcceptFocus);
        marker->setAttribute(Qt::WA_ShowWithoutActivating);
        marker->setAttribute(Qt::WA_TranslucentBackground);
        marker->setFocusPolicy(Qt::NoFocus);
        marker->resize(markerSize, markerSize);
        marker->setCursor(Qt::PointingHandCursor);
        marker->setWindowTitle("简助手置顶标记");
        marker->setAccessibleName("取消置顶 " + entry.title);
        marker->setToolTip("取消置顶");
        marker->setProperty("deskAllowTooltip", true);
        const HWND handle = entry.markerHandle();
        entry.propertyToken = handle;
        if (GetPropW(target, pinProperty) || !SetPropW(target, pinProperty, handle))
        {
            showError("无法管理此窗口的置顶状态。");
            return false;
        }
        if (!setTopmost(target, true) || !entry.exists() || !topmost(target))
        {
            if (entry.exists())
                RemovePropW(target, pinProperty);
            showError("无法置顶此窗口，请确认窗口可用。");
            return false;
        }
        QObject::connect(marker, &QPushButton::clicked, &owner, [this, target] { unpin(target); },
                         Qt::QueuedConnection);
        pins.push_back(std::move(entry));
        rebuildList();
        positionMarker(pins.back());
        return true;
    }

    bool unpin(HWND target)
    {
        const auto pin = std::find_if(pins.begin(), pins.end(), [target](const PinnedWindow &entry) {
            return entry.target == target;
        });
        if (pin == pins.end())
            return false;
        if (pin->exists())
        {
            if (topmost(target) && (!setTopmost(target, false) || topmost(target)))
            {
                showError("暂时无法取消置顶，请在窗口响应后重试。");
                return false;
            }
            RemovePropW(target, pinProperty);
        }
        pins.erase(pin);
        rebuildList();
        return true;
    }

    void copyColor(const QString &value)
    {
        auto *clipboard = QApplication::clipboard();
        clipboard->setText(value);
        const bool copied = clipboard->text() == value;
        if (copied)
            notifications.showMessage("复制成功", Notification::Tone::Success);
        else
            showError("剪贴板暂不可用，请重新复制色值。");
    }

    void openColorFormats(ColorSwatch &swatch)
    {
        const auto color = swatch.sample();
        const QString rgb = QStringLiteral("rgb(%1, %2, %3)").arg(color.red()).arg(color.green()).arg(color.blue());
        const QString hsl = QStringLiteral("hsl(%1, %2%, %3%)")
                                .arg(qMax(0.0, color.hslHueF() * 360.0), 0, 'f', 2)
                                .arg(color.hslSaturationF() * 100.0, 0, 'f', 2)
                                .arg(color.lightnessF() * 100.0, 0, 'f', 2);
        QMenu menu(&swatch);
        menu.setAccessibleName("色值，选择一个格式复制");
        PanelStyle::styleMenu(menu);
        for (const auto &[format, value] : {std::pair{QStringLiteral("HEX"), hexValue(color)},
                                            std::pair{QStringLiteral("RGB"), rgb},
                                            std::pair{QStringLiteral("HSL"), hsl}})
        {
            auto *action = menu.addAction(format + "    " + value);
            action->setData(value);
        }
        const auto *screen = PanelStyle::controlScreen(swatch);
        const auto bounds = PanelStyle::controlPopupBounds(swatch, menu.sizeHint(), *screen);
        if (const auto *selected = menu.exec(bounds.topLeft()))
            copyColor(selected->data().toString());
    }

    void refreshColors()
    {
        emptyColor->setVisible(recentColors.isEmpty());
        colorHistory->setVisible(!recentColors.isEmpty());
        colorList->setAlignment(recentColors.isEmpty() ? Qt::Alignment{} : Qt::AlignTop);
        colorHistory->setCount(int(recentColors.size()));
        for (int i = 0; i < recentColorLimit; ++i)
        {
            if (i < recentColors.size())
                swatches[i]->showColor(QColor::fromRgb(recentColors[i]));
            else
                swatches[i]->hide();
        }
    }

    void rememberColor(QColor color)
    {
        recentColors.removeAll(color.rgb());
        recentColors.prepend(color.rgb());
        if (recentColors.size() > recentColorLimit)
            recentColors.removeLast();
        QStringList stored;
        for (const auto sample : recentColors)
            stored.append(hexValue(QColor::fromRgb(sample)));
        settings.setValue(historyKey, stored);
        refreshColors();
        copyColor(hexValue(color));
    }
};

Toolbox::Toolbox(QVBoxLayout *page, QSettings &settings, Notification &notifications,
                 QObject *parent, std::function<void(Tool)> launch)
    : QObject(parent), state(std::make_unique<State>(*this, page, settings, notifications, launch))
{
}

Toolbox::~Toolbox() = default;

bool Toolbox::run(Tool tool)
{
    state->notifications.dismiss();
    for (auto &pin : state->pins)
        pin.marker->hide();
    state->track.stop();
    const auto restore = qScopeGuard([this] {
        state->picker = nullptr;
        state->updatePins();
        if (!state->pins.empty())
            state->track.start(90);
    });
    try
    {
        DwmFlush();
        const auto desktop = freezeDesktop();
        Picker picker(desktop, tool);
        state->picker = &picker;
        const auto point = picker.exec();
        state->picker = nullptr;
        if (point)
        {
            if (tool == Tool::PickColor)
                state->rememberColor(desktop.image.pixelColor(*point - desktop.bounds.topLeft()));
            else if (const auto *entry = windowAt(desktop, *point))
                return state->pin(*entry);
        }
    }
    catch (const std::exception &error)
    {
        state->showError(QString::fromUtf8(error.what()));
    }
    return false;
}

void Toolbox::cancelSelection()
{
    if (state->picker)
        state->picker->finish(false);
}

void Toolbox::releasePins()
{
    state->releasePins();
}

void Toolbox::refreshTheme()
{
    state->refreshIcons();
    state->alarms.refreshTheme();
    state->rebuildList();
}
