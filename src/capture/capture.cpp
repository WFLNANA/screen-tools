#include "capture.h"
#include "longshot.h"
#include "screenshotocr.h"
#include "ui/panelstyle.h"
#include "recordingregion.h"
#include "recording/recordresolution.h"
#include <dwmapi.h>
#include <algorithm>
#include <iterator>
#include <utility>
#include <stdexcept>
#include <windows.h>

namespace
{
QRect visibleWindow(HWND window, const DesktopFrame &frame)
{
    if (!IsWindowVisible(window) || IsIconic(window) || window == GetShellWindow() || window == GetDesktopWindow())
        return {};
    const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if ((style & WS_EX_NOACTIVATE) || ((style & WS_EX_LAYERED) && (style & WS_EX_TRANSPARENT)))
        return {};
    wchar_t className[64]{};
    GetClassNameW(window, className, int(std::size(className)));
    const auto name = QString::fromWCharArray(className);
    if (name == "Progman" || name == "WorkerW" || name == "Shell_TrayWnd" || name == "Shell_SecondaryTrayWnd" ||
        name == "#32768")
        return {};
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked)
        return {};
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) &&
        !GetWindowRect(window, &r))
        return {};
    const QRect bounds(r.left, r.top, r.right - r.left, r.bottom - r.top);
    QRect visible;
    for (const auto &tile : frame.monitors)
        visible = visible.united(bounds.intersected(tile.physical));
    return visible;
}

void snapshotWindows(DesktopFrame &frame)
{
    const HWND foreground = GetForegroundWindow();
    QSet<HWND> visited;
    // Take the same front-to-back snapshot as the desktop image, before Qt shows its overlays.
    for (HWND window = GetTopWindow(nullptr); window && !visited.contains(window); window = GetWindow(window, GW_HWNDNEXT))
    {
        visited.insert(window);
        const QRect visible = visibleWindow(window, frame);
        if (visible.isEmpty())
            continue;
        DWORD process = 0;
        const DWORD thread = GetWindowThreadProcessId(window, &process);
        frame.windows.append({visible, reinterpret_cast<quintptr>(window), process, thread});
        if (window == foreground)
            frame.foregroundWindow = visible;
    }
}
} // namespace

DesktopFrame freezeDesktop(const QList<DesktopDisplay> &selected)
{
    DesktopFrame f;
    for (auto *screen : QGuiApplication::screens())
    {
        const auto display = desktopDisplayFor(*screen);
        if (!display)
        {
            if (selected.isEmpty())
                throw std::runtime_error("无法读取显示器的物理坐标。");
            continue;
        }
        if (!selected.isEmpty() && !displayAvailable(*display, selected))
            continue;
        f.monitors.append({screen, display->bounds});
        f.bounds = f.bounds.united(display->bounds);
    }
    if (!selected.isEmpty() && f.monitors.size() != selected.size())
        throw std::runtime_error("显示器布局已变化，请重新截图。");
    if (f.bounds.isEmpty())
        throw std::runtime_error("无法分配桌面图像。");
    snapshotWindows(f);
    QPainter painter;
    for (const auto &tile : f.monitors)
    {
        auto shot = tile.screen->grabWindow(0).toImage();
        if (shot.isNull())
            throw std::runtime_error("显示器暂时无法截图。");
        shot.setDevicePixelRatio(1);
        // A native single-screen grab is already the complete canvas.
        if (f.monitors.size() == 1 && shot.size() == f.bounds.size() && shot.format() == QImage::Format_RGB32)
        {
            f.image = std::move(shot);
            return f;
        }
        if (f.image.isNull())
        {
            f.image = QImage(f.bounds.size(), QImage::Format_RGB32);
            if (f.image.isNull())
                throw std::runtime_error("无法分配桌面图像。");
            f.image.fill(Qt::black);
            painter.begin(&f.image);
        }
        painter.drawImage(tile.physical.translated(-f.bounds.topLeft()), shot);
    }
    return f;
}

QString saveScreenshotPng(const QImage &image, const QString &path)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    if (!image.save(&file, "PNG"))
        return file.error() == QFileDevice::NoError ? QStringLiteral("无法编码 PNG 图像。") : file.errorString();
    return file.commit() ? QString{} : file.errorString();
}

namespace
{
enum class Tool
{
    Select,
    Rectangle,
    Ellipse,
    Arrow,
    Pen,
    Text,
    Mosaic,
    Sequence,
    Scroll,
    Pin,
    Ocr,
    Color,
    Undo,
    Timing,
    Save,
    Cancel,
    Copy
};
enum class Gesture
{
    None,
    Pending,
    Select,
    Move,
    Resize,
    Draw
};
QIcon icon(Tool tool, QColor color)
{
    QPixmap pix(48, 48);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);
    p.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&](int a, int b, int c, int d) { p.drawLine(a, b, c, d); };
    switch (tool)
    {
    case Tool::Select:
        p.drawPolygon(QPolygonF{{5, 3}, {18, 12}, {12, 13}, {9, 19}});
        break;
    case Tool::Rectangle:
        p.drawRoundedRect(QRectF(3.5, 5, 17, 14), 1, 1);
        break;
    case Tool::Ellipse:
        p.drawEllipse(QRectF(3.5, 4.5, 17, 15));
        break;
    case Tool::Arrow:
        line(4, 18, 19, 5);
        line(11, 5, 19, 5);
        line(19, 5, 19, 13);
        break;
    case Tool::Pen:
        p.drawPolygon(QPolygonF{{4, 19}, {5, 14}, {15, 4}, {19, 8}, {9, 18}});
        line(13, 6, 17, 10);
        break;
    case Tool::Text:
        line(4, 6, 20, 6);
        line(12, 6, 12, 19);
        line(9, 19, 15, 19);
        break;
    case Tool::Mosaic:
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 3; ++x)
            {
                QColor cell = color;
                cell.setAlpha((x + y) % 2 ? 100 : 255);
                p.fillRect(QRectF(4 + x * 5, 4 + y * 5, 4, 4), cell);
            }
        break;
    case Tool::Sequence:
        p.drawEllipse(QRectF(4, 4, 16, 16));
        line(10, 10, 12, 8);
        line(12, 8, 12, 16);
        break;
    case Tool::Scroll:
        p.drawRoundedRect(QRectF(5, 2, 14, 20), 2, 2);
        line(12, 6, 12, 17);
        line(9, 14, 12, 17);
        line(12, 17, 15, 14);
        break;
    case Tool::Pin:
        p.drawPolygon(QPolygonF{{11, 3}, {20, 11}, {17, 12}, {14, 15}, {14, 18}, {6, 10}, {9, 10}, {12, 7}});
        line(10, 14, 4, 20);
        break;
    case Tool::Ocr:
        return PanelStyle::icon(PanelStyle::Glyph::TextScan, false, color);
    case Tool::Color:
        p.setPen(QPen(PanelStyle::tokens().hudMuted, 1));
        p.setBrush(color);
        p.drawEllipse(QRectF(4, 4, 16, 16));
        break;
    case Tool::Undo: {
        QPainterPath path(QPointF(5, 9));
        path.lineTo(14, 9);
        path.cubicTo(22, 9, 22, 19, 14, 19);
        p.drawPath(path);
        line(5, 9, 10, 4);
        line(5, 9, 10, 14);
        break;
    }
    case Tool::Save:
        line(12, 3, 12, 14);
        line(8, 10, 12, 14);
        line(12, 14, 16, 10);
        line(4, 15, 4, 19);
        line(4, 19, 20, 19);
        line(20, 19, 20, 15);
        break;
    case Tool::Cancel:
        line(6, 6, 18, 18);
        line(18, 6, 6, 18);
        break;
    case Tool::Copy:
        line(4, 12, 10, 18);
        line(10, 18, 20, 6);
        break;
    }
    p.end();
    pix.setDevicePixelRatio(2);
    return QIcon(pix);
}

struct Stroke
{
    Tool tool = Tool::Pen;
    QPoint first, last;
    QPolygon trail;
    QColor color;
    int width = 3;
    QString text;
};

void paintStroke(QPainter &p, const Stroke &s, const DesktopFrame &f, QHash<int, QImage> &levels)
{
    const QRect area = QRect(s.first, s.last).normalized();
    p.save();
    p.setPen(QPen(s.color, s.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch (s.tool)
    {
    case Tool::Rectangle:
        p.drawRect(area);
        break;
    case Tool::Ellipse:
        p.drawEllipse(area);
        break;
    case Tool::Arrow: {
        QLineF shaft(s.first, s.last);
        p.drawLine(shaft);
        if (shaft.length() > 0)
        {
            QLineF head(s.last, s.first);
            head.setLength(qMin(shaft.length(), s.width * 5.0));
            head.setAngle(head.angle() + 27);
            p.drawLine(head);
            head.setAngle(head.angle() - 54);
            p.drawLine(head);
        }
        break;
    }
    case Tool::Pen:
        if (s.trail.size() > 1)
            p.drawPolyline(s.trail);
        else
            p.drawPoint(s.first);
        break;
    case Tool::Text: {
        QFont font("Microsoft YaHei UI");
        font.setPixelSize(qMax(16, s.width * 7));
        p.setFont(font);
        p.drawText(s.first + QPoint(0, QFontMetrics(font).ascent()), s.text);
        break;
    }
    case Tool::Sequence: {
        const int radius = qMax(10, s.width * 4);
        QRect badge(s.first - QPoint(radius, radius), QSize(2 * radius + 1, 2 * radius + 1));
        p.setPen(Qt::NoPen);
        p.setBrush(s.color);
        p.drawEllipse(badge);
        QFont font;
        font.setBold(true);
        font.setPixelSize(radius + 2);
        p.setFont(font);
        p.setPen(Qt::white);
        p.drawText(badge, Qt::AlignCenter, s.text);
        break;
    }
    case Tool::Mosaic: {
        const int cell = qMax(6, s.width * 3);
        if (!levels.contains(cell))
            levels.insert(cell, f.image.scaled(qMax(1, f.image.width() / cell), qMax(1, f.image.height() / cell),
                                               Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        const qreal radius = qMax(7, s.width * 4);
        QPainterPath mask;
        if (s.trail.size() < 2)
            mask.addEllipse(s.first, radius, radius);
        else
        {
            QPainterPath line(s.trail.first());
            for (int i = 1; i < s.trail.size(); ++i)
                line.lineTo(s.trail[i]);
            QPainterPathStroker brush;
            brush.setWidth(2 * radius);
            brush.setCapStyle(Qt::RoundCap);
            brush.setJoinStyle(Qt::RoundJoin);
            mask = brush.createStroke(line);
        }
        p.setClipPath(mask, Qt::IntersectClip);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(f.bounds, levels.value(cell));
        break;
    }
    default:
        break;
    }
    p.restore();
}

class Overlay;
struct Session
{
    const DesktopFrame &frame;
    bool editing;
    QString directory;
    QEventLoop loop;
    QList<Overlay *> views;
    QRect selection, originalRect, target;
    QPoint anchor, pointer;
    Tool tool = Tool::Select;
    Gesture gesture = Gesture::None;
    Qt::Edges edges;
    QColor color = QColor("#f04445");
    int strokeWidth = 3;
    QList<Stroke> strokes;
    Stroke live;
    Overlay *barOwner = nullptr;
    QPointer<QLineEdit> editor;
    QPoint textPoint;
    int textWidth = 3;
    mutable QHash<int, QImage> mosaicLevels;
    bool scrolling = false;
    bool extractOnConfirm = false;
    bool targeting = false;
    bool targetIsWindow = false;
    QString selectionHint = "单击或 Enter 选中 · 拖动框选 · Esc 退出";
    bool accepted = false;
    bool exiting = false;
    bool timingOpen = false;
    ExtractScreenshotText extractText;
    std::optional<TimedScreenshotOptions> timing;
    std::optional<TimedScreenshotSelection> timedSelection;
    std::function<void(const QRect &)> recordingRegionChanged;

    Session(const DesktopFrame &f, bool edit, QString dir, ExtractScreenshotText extract = {})
        : frame(f), editing(edit), directory(std::move(dir)), extractText(std::move(extract))
    {
    }
    void beginTargeting();
    void updateTarget(QPoint point);
    void refresh();
    void placeBar();
    void finishText();
    void undo();
    void finish(bool accept);
    QImage result() const;
};

class PinnedImage final : public QWidget
{
    QImage image;
    QPoint dragOffset;

  public:
    PinnedImage(QImage content, QScreen *screen, QPoint at, qreal scale)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint), image(std::move(content))
    {
        setObjectName("pinnedCapture");
        setWindowTitle("桌面贴图");
        setAttribute(Qt::WA_DeleteOnClose);
        setAttribute(Qt::WA_QuitOnClose, false);
        setAccessibleDescription("拖动移动 · 双击或 Esc 关闭 · 右键复制");
        setFocusPolicy(Qt::StrongFocus);
        setScreen(screen);
        const auto work = screen->availableGeometry();
        QSize shown = QSizeF(image.size() / scale).toSize().boundedTo(image.size());
        if (shown.width() > work.width() || shown.height() > work.height())
            shown.scale(work.size(), Qt::KeepAspectRatio);
        resize(shown.expandedTo(QSize(1, 1)));
        move(qBound(work.left(), at.x(), work.right() - width() + 1),
             qBound(work.top(), at.y(), work.bottom() - height() + 1));
        connect(qApp, &QCoreApplication::aboutToQuit, this, &QWidget::close);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(rect(), image);
        p.setPen(PanelStyle::tokens().overlayBorder);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
            dragOffset = e->globalPosition().toPoint() - frameGeometry().topLeft();
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            move(e->globalPosition().toPoint() - dragOffset);
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
            close();
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape)
            close();
        else if (e->matches(QKeySequence::Copy))
            QGuiApplication::clipboard()->setImage(image);
    }
    void contextMenuEvent(QContextMenuEvent *e) override
    {
        QMenu menu(this);
        PanelStyle::styleMenu(menu);
        auto *copy = menu.addAction("复制图像");
        auto *dismiss = menu.addAction("关闭贴图");
        auto *action = menu.exec(e->globalPos());
        if (action == copy)
            QGuiApplication::clipboard()->setImage(image);
        else if (action == dismiss)
            close();
    }
};

QCursor selectionCursor(bool recording, qreal scale)
{
    QPixmap image(qRound(34 * scale), qRound(34 * scale));
    image.setDevicePixelRatio(scale);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    const QLineF cross[] = {{2, 12, 9, 12}, {15, 12, 22, 12}, {12, 2, 12, 9}, {12, 15, 12, 22}};
    for (auto pen : {QPen(Qt::black, 3.5), QPen(Qt::white, 1.5)})
    {
        p.setPen(pen);
        p.drawLines(cross, 4);
    }
    p.setPen(QPen(Qt::white, 1.5));
    const PanelStyle::ThemeTokens &tokens = PanelStyle::tokens();
    if (recording)
    {
        p.setBrush(tokens.recording);
        p.drawEllipse(QRectF(19, 19, 12, 12));
    }
    else
    {
        p.setBrush(tokens.selectionInk);
        p.drawRoundedRect(QRectF(17, 19, 15, 11), 2, 2);
        p.drawEllipse(QPointF(24.5, 24.5), 2.8, 2.8);
    }
    p.end();
    return QCursor(image, 12, 12);
}

class Overlay final : public QWidget
{
    Session &s;
    const MonitorTile tile;
    QCursor selector;
    QFrame *bar = nullptr;
    QWidget *timingRow = nullptr;
    QToolButton *timingStart = nullptr;
    std::function<void()> updateTimingControls;
    QToolButton *timingButton = nullptr;
    QToolButton *undoButton = nullptr;
    int cursorBrushRadius = 0;
    QCursor brushCursor;
    std::optional<QPoint> pressPixel, releasePixel;
    QFrame *options = nullptr;
    QList<QPair<int, QToolButton *>> widths;
    QList<QPair<QColor, QToolButton *>> colors;
    QList<QPair<Tool, QToolButton *>> buttons;

    QRectF local(QRect area) const
    {
        area.translate(-tile.physical.topLeft());
        const qreal sx = qreal(width()) / tile.physical.width();
        const qreal sy = qreal(height()) / tile.physical.height();
        return {area.x() * sx, area.y() * sy, area.width() * sx, area.height() * sy};
    }
    QPoint physical(QMouseEvent *e)
    {
        if (e->spontaneous())
        {
            auto *point = e->type() == QEvent::MouseButtonPress ? &pressPixel :
                          e->type() == QEvent::MouseButtonRelease ? &releasePixel : nullptr;
            if (point && *point)
            {
                const QPoint pixel = **point;
                point->reset();
                return pixel;
            }
        }
        const QPointF global = e->globalPosition();
        for (const auto &t : s.frame.monitors)
        {
            const QRect g = t.screen->geometry();
            if (QRectF(g).contains(global))
            {
                const qreal x = (global.x() - g.x()) * t.physical.width() / g.width();
                const qreal y = (global.y() - g.y()) * t.physical.height() / g.height();
                return t.physical.topLeft() + QPoint(qFloor(x + 1e-6), qFloor(y + 1e-6));
            }
        }
        return tile.physical.topLeft() + QPoint(qFloor(e->position().x() * tile.physical.width() / width()),
                                                qFloor(e->position().y() * tile.physical.height() / height()));
    }
    QPoint bounded(QPoint where, QRect area) const
    {
        return {qBound(area.left(), where.x(), area.right()), qBound(area.top(), where.y(), area.bottom())};
    }
    int penWidth() const
    {
        return qMax(2, qRound(s.strokeWidth * qreal(tile.physical.width()) / qMax(1, width())));
    }
    Qt::Edges hitEdges(QPoint pt) const
    {
        const QRect r = s.selection;
        const int tol = qMax(3, qRound(6 * qreal(tile.physical.width()) / qMax(1, width())));
        if (!r.adjusted(-tol, -tol, tol, tol).contains(pt))
            return {};
        Qt::Edges sides;
        if (qAbs(pt.x() - r.left()) <= tol)
            sides |= Qt::LeftEdge;
        else if (qAbs(pt.x() - r.right()) <= tol)
            sides |= Qt::RightEdge;
        if (qAbs(pt.y() - r.top()) <= tol)
            sides |= Qt::TopEdge;
        else if (qAbs(pt.y() - r.bottom()) <= tol)
            sides |= Qt::BottomEdge;
        return sides;
    }
    void startText(QPoint where)
    {
        s.finishText();
        s.textPoint = where;
        s.textWidth = penWidth();
        auto *edit = new QLineEdit(this);
        s.editor = edit;
        edit->setObjectName("captureText");
        edit->setPlaceholderText("输入文字");
        const PanelStyle::ThemeTokens &t = PanelStyle::tokens();
        const QColor surface = s.color.lightness() > 120 ? t.overlayBadge : t.overlayBadgeInk;
        edit->setStyleSheet(QString("QLineEdit{color:%1;background:%2;border:0;outline:0;border-radius:%3px;padding:2px 6px;}")
                                .arg(s.color.name(), PanelStyle::cssColor(surface))
                                .arg(t.radiusChip));
        QFont font("Microsoft YaHei UI");
        font.setPixelSize(19);
        edit->setFont(font);
        const int boxW = qMin(230, width()), boxH = qMin(32, height());
        const QPointF pos = local(QRect(where, QSize(1, 1))).topLeft();
        edit->setGeometry(qBound(0, qFloor(pos.x()), width() - boxW), qBound(0, qFloor(pos.y()), height() - boxH), boxW,
                          boxH);
        edit->installEventFilter(this);
        connect(edit, &QLineEdit::editingFinished, this, [this] { s.finishText(); });
        edit->show();
        edit->setFocus();
    }
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if (obj == s.editor && event->type() == QEvent::KeyPress &&
            static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
        {
            s.editor->clear();
            s.finishText();
            setFocus();
            return true;
        }
        return QWidget::eventFilter(obj, event);
    }
    void save()
    {
        s.finishText();
        QString suggestion =
            QDir(s.directory).filePath("截图_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + ".png");
        QDir().mkpath(s.directory);
        QFileDialog dialog(this, "保存截图", suggestion, "PNG 图片 (*.png)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix("png");
        if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
            return;
        const auto error = saveScreenshotPng(s.result(), dialog.selectedFiles().first());
        if (error.isEmpty())
            s.finish(true);
        else
            PanelStyle::information(this, "保存截图失败", error, QMessageBox::Warning);
    }
    void copy()
    {
        s.finishText();
        QGuiApplication::clipboard()->setImage(s.result());
        s.finish(true);
    }
    void action(Tool value)
    {
        s.finishText();
        if (value == Tool::Timing)
        {
            s.timingOpen = !s.timingOpen;
            s.refresh();
            if (s.timingOpen)
                timingStart->setFocus(Qt::OtherFocusReason);
            return;
        }
        s.timingOpen = false;
        switch (value)
        {
        case Tool::Scroll:
            if (!validLongShotRegion(s.selection))
            {
                PanelStyle::information(this, "长截图", "请调整选区至至少 40 × 80 像素，面积不超过 4000 万像素。");
                return;
            }
            s.scrolling = true;
            s.finish(true);
            return;
        case Tool::Undo:
            s.undo();
            break;
        case Tool::Save:
            save();
            break;
        case Tool::Copy:
            copy();
            break;
        case Tool::Ocr: {
            QPointer<QWidget> focus = focusWidget();
            auto bounds = local(s.selection.intersected(tile.physical)).toAlignedRect();
            bounds.moveTopLeft(mapToGlobal(bounds.topLeft()));
            setProperty("captureBounds", bounds);
            s.extractText(s.result(), *this);
            if (!s.exiting)
            {
                activateWindow();
                if (focus)
                    focus->setFocus(Qt::OtherFocusReason);
            }
            return;
        }
        case Tool::Cancel:
            s.finish(false);
            break;
        case Tool::Pin: {
            const QPoint at = mapToGlobal(local(s.selection.intersected(tile.physical)).topLeft().toPoint());
            auto *pin = new PinnedImage(s.result(), tile.screen, at, qreal(tile.physical.width()) / width());
            s.finish(true);
            QTimer::singleShot(0, pin, [pin] {
                pin->show();
                pin->raise();
            });
            break;
        }
        default:
            s.tool = s.tool == value ? Tool::Select : value;
            break;
        }
        s.refresh();
    }

    void createTimingRow(QVBoxLayout &rows)
    {
        timingRow = new QWidget(bar);
        timingRow->setObjectName("captureTiming");
        timingRow->setAccessibleName("定时截图方式");
        const bool compact = width() < 540;
        auto *layout = new QBoxLayout(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, timingRow);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);
        auto *modes = new QHBoxLayout;
        modes->setSpacing(4);
        if (compact)
            layout->addLayout(modes);
        else
            layout->addLayout(modes, 0);
        auto addMode = [&](TimedScreenshotOptions::Mode mode, const QString &title, const QString &name) {
            auto *button = new QToolButton(timingRow);
            button->setProperty("timedMode", true);
            button->setText(title);
            button->setAccessibleName(name);
            button->setCheckable(true);
            button->setFocusPolicy(Qt::StrongFocus);
            button->setCursor(Qt::PointingHandCursor);
            button->setMinimumHeight(34);
            modes->addWidget(button);
            connect(button, &QToolButton::clicked, this, [this, mode] {
                s.timing->mode = mode;
                s.refresh();
            });
            return button;
        };
        auto *burstMode = addMode(TimedScreenshotOptions::Burst, "连续", "连续截图模式");
        auto *delayMode = addMode(TimedScreenshotOptions::Delayed, "延时", "延时截图模式");
        if (compact)
            modes->addStretch();

        auto *fields = new QStackedWidget(timingRow);
        layout->addWidget(fields);
        auto fieldGroup = [fields] {
            auto *page = new QWidget;
            auto *row = new QHBoxLayout(page);
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(5);
            fields->addWidget(page);
            return row;
        };
        auto addNumber = [&](QHBoxLayout &row, const QString &label, const QString &name, const QString &unit,
                             int minimum, int maximum, int TimedScreenshotOptions::*member) {
            auto *field = new QSpinBox;
            field->setAccessibleName(name);
            field->setRange(minimum, maximum);
            field->setValue((*s.timing).*member);
            field->setSuffix(unit);
            field->setKeyboardTracking(false);
            field->setButtonSymbols(QAbstractSpinBox::NoButtons);
            field->setMinimumWidth(66);
            field->setMinimumHeight(30);
            auto *caption = new QLabel(label);
            caption->setBuddy(field);
            row.addWidget(caption);
            row.addWidget(field);
            connect(field, &QSpinBox::valueChanged, this, [this, member](int value) { (*s.timing).*member = value; });
            return field;
        };
        auto *burst = fieldGroup();
        auto *interval = addNumber(*burst, "间隔", "截图间隔", " 秒", 1, TimedScreenshotOptions::maximumInterval,
                                   &TimedScreenshotOptions::intervalSeconds);
        auto *count = addNumber(*burst, "次数", "截图次数", " 张", TimedScreenshotOptions::minimumCount,
                                TimedScreenshotOptions::maximumCount, &TimedScreenshotOptions::count);
        burst->addStretch();
        auto *delayed = fieldGroup();
        auto *delay = addNumber(*delayed, "延时", "延时时间", " 秒", 1, TimedScreenshotOptions::maximumDelay,
                                &TimedScreenshotOptions::delaySeconds);
        delayed->addStretch();

        timingStart = new QToolButton(timingRow);
        timingStart->setObjectName("capturePrimary");
        timingStart->setCursor(Qt::PointingHandCursor);
        timingStart->setFocusPolicy(Qt::StrongFocus);
        timingStart->setMinimumSize(90, 34);
        layout->addWidget(timingStart, 0, Qt::AlignLeft);
        connect(timingStart, &QToolButton::clicked, this, [this, interval, count, delay] {
            for (auto *field : {interval, count, delay})
                if (field->isVisible())
                    field->interpretText();
            s.timedSelection = TimedScreenshotSelection{s.selection, *s.timing};
            s.finish(true);
        });
        updateTimingControls = [this, burstMode, delayMode, fields, interval, count, delay] {
            const auto &options = *s.timing;
            const bool isDelayed = options.mode == TimedScreenshotOptions::Delayed;
            burstMode->setChecked(!isDelayed);
            delayMode->setChecked(isDelayed);
            fields->setCurrentIndex(options.mode);
            if (interval->value() != options.intervalSeconds)
                interval->setValue(options.intervalSeconds);
            if (count->value() != options.count)
                count->setValue(options.count);
            if (delay->value() != options.delaySeconds)
                delay->setValue(options.delaySeconds);
            const auto name = isDelayed ? QStringLiteral("延时截图") : QStringLiteral("连续截图");
            timingStart->setText(name);
            timingStart->setAccessibleName(name);
        };
        updateTimingControls();
        rows.addWidget(timingRow);
        timingRow->hide();
        QWidget::setTabOrder(timingButton, burstMode);
        QWidget::setTabOrder(burstMode, delayMode);
        QWidget::setTabOrder(delayMode, interval);
        QWidget::setTabOrder(interval, count);
        QWidget::setTabOrder(count, delay);
        QWidget::setTabOrder(delay, timingStart);
    }

    void createBar()
    {
        const PanelStyle::ThemeTokens &t = PanelStyle::tokens();
        const QString surface = PanelStyle::cssColor(t.hudSurface);
        const QString border = PanelStyle::cssColor(t.hudBorder);
        bar = new QFrame(this);
        bar->setObjectName("captureTools");
        bar->setAccessibleName("截图工具栏");
        bar->setCursor(Qt::ArrowCursor);
        const QString buttonStyle = QString(
            "QToolButton{background:transparent;border:0;outline:0;border-radius:%6px;padding:0;color:%1;}"
            "QToolButton:enabled:hover{background:%2;}"
            "QToolButton:checked,QToolButton:enabled:pressed{background:%3;}"
            "QToolButton:focus{border:1px solid %1;}"
            "QToolButton[timedMode=\"true\"]{padding:0 8px;}"
            "QToolButton[timedMode=\"true\"]:checked{background:%3;}"
            "QToolButton#capturePrimary{background:%7;color:%8;font-weight:600;padding:0 10px;}"
            "QToolButton#capturePrimary:hover{background:%9;}"
            "QToolButton#capturePrimary:pressed{background:%10;}")
            .arg(PanelStyle::cssColor(t.hudInk), PanelStyle::cssColor(t.hudHover), PanelStyle::cssColor(t.hudPressed))
            .arg(t.radiusChip + 1)
            .arg(PanelStyle::cssGradient(t.accentFrom, t.accentTo), PanelStyle::cssColor(t.accentInk))
            .arg(PanelStyle::cssColor(t.accentTo), PanelStyle::cssColor(t.accentPressed));
        const QString frameStyle = QString("QFrame#%1{background:%2;border:0 solid %3;border-radius:%4px;}");
        const auto numberStyle = QString("QWidget#captureTiming QLabel{color:%1;}"
                                         "QWidget#captureTiming QSpinBox{background:%2;color:%1;border:1px solid %3;"
                                         "border-radius:%4px;padding:2px 4px;}"
                                         "QWidget#captureTiming QSpinBox:focus{border-color:%5;}")
            .arg(PanelStyle::cssColor(t.hudInk), surface, border)
            .arg(t.radiusControl)
            .arg(PanelStyle::cssColor(t.accentTo));
        bar->setStyleSheet(frameStyle.arg("captureTools", surface, border).arg(t.radiusPopup) + buttonStyle + numberStyle);
        auto *rows = new QVBoxLayout(bar);
        rows->setContentsMargins(6, 6, 6, 6);
        rows->setSpacing(4);
        const struct
        {
            Tool tool;
            QString label;
            bool divider;
        } tools[] = {{Tool::Select, "调整选区", false},
                     {Tool::Rectangle, "矩形", true},
                     {Tool::Ellipse, "椭圆", false},
                     {Tool::Arrow, "箭头", false},
                     {Tool::Pen, "画笔", false},
                     {Tool::Text, "文字", false},
                     {Tool::Mosaic, "马赛克", false},
                     {Tool::Sequence, "序号", false},
                     {Tool::Undo, "撤销 (Ctrl+Z)", false},
                     {Tool::Scroll, "滚动长截图", true},
                     {Tool::Pin, "贴到桌面", false},
                     {Tool::Ocr, "提取文字", false},
                     {Tool::Timing, "定时截图", false},
                     {Tool::Save, "保存 PNG (Ctrl+S)", false},
                     {Tool::Cancel, "取消 (Esc)", true},
                     {Tool::Copy, "复制并完成 (Enter)", false}};
        QHBoxLayout *commandRow = nullptr;
        int rowWidth = 0;
        for (const auto &entry : tools)
        {
            if (entry.tool == Tool::Timing && !s.timing)
                continue;
            auto *b = new QToolButton(bar);
            const bool primary = entry.tool == Tool::Copy;
            const bool timing = entry.tool == Tool::Timing;
            b->setIcon(timing ? PanelStyle::icon(PanelStyle::Glyph::Alarm, false, t.hudInk)
                              : icon(entry.tool, primary ? t.accentInk : t.hudInk));
            b->setIconSize({19, 19});
            b->setAccessibleName(entry.label);
            b->setToolTip(entry.label);
            b->setFocusPolicy(Qt::StrongFocus);
            b->setCheckable(entry.tool <= Tool::Sequence || timing);
            if (entry.tool == Tool::Ocr || timing)
            {
                b->setText(entry.label);
                b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                b->setObjectName(timing ? "captureTimingToggle" : "captureExtractText");
                if (timing)
                    timingButton = b;
            }
            if (primary)
            {
                b->setObjectName("capturePrimary");
                b->setText("复制并完成");
                b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            }
            const int itemWidth = primary ? qMax(118, b->sizeHint().width()) :
                                  (entry.tool == Tool::Ocr || timing) ? b->sizeHint().width() + 6 : 34;
            b->setFixedSize(itemWidth, 34);
            constexpr int spacing = 3, dividerWidth = 5;
            if (!commandRow || rowWidth + spacing + (entry.divider ? dividerWidth + spacing : 0) + itemWidth > width() - 28)
            {
                commandRow = new QHBoxLayout;
                commandRow->setSpacing(spacing);
                rows->addLayout(commandRow);
                rows->setAlignment(commandRow, Qt::AlignLeft);
                rowWidth = 0;
            }
            if (rowWidth && entry.divider)
            {
                auto *divider = new QFrame(bar);
                divider->setFixedSize(1, 18);
                divider->setStyleSheet("background:" + border + ";");
                commandRow->addSpacing(dividerWidth - 1);
                commandRow->addWidget(divider, 0, Qt::AlignVCenter);
                rowWidth += dividerWidth + spacing;
            }
            commandRow->addWidget(b);
            rowWidth += rowWidth ? spacing + itemWidth : itemWidth;
            buttons.append({entry.tool, b});
            connect(b, &QToolButton::clicked, this, [this, t = entry.tool] { action(t); });
            if (entry.tool == Tool::Undo)
                undoButton = b;
        }
        if (s.timing)
            createTimingRow(*rows);
        bar->adjustSize();
        options = new QFrame(this);
        options->setObjectName("capturePenOptions");
        options->setAccessibleName("标注选项");
        options->setCursor(Qt::ArrowCursor);
        options->setStyleSheet(frameStyle.arg("capturePenOptions", surface, border).arg(t.radiusPopup) + buttonStyle);
        auto *row = new QHBoxLayout(options);
        row->setContentsMargins(5, 3, 5, 3);
        row->setSpacing(2);
        auto option = [&](QString label, QIcon optIcon) {
            auto *b = new QToolButton(options);
            b->setAccessibleName(label);
            b->setToolTip(label);
            b->setCheckable(true);
            b->setIcon(optIcon);
            b->setIconSize({16, 16});
            b->setFixedSize(27, 28);
            b->setFocusPolicy(Qt::StrongFocus);
            row->addWidget(b);
            return b;
        };
        for (int size : {2, 3, 6})
        {
            QPixmap dot(32, 32);
            dot.fill(Qt::transparent);
            QPainter p(&dot);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(t.hudInk);
            const int radius = 2 + size;
            p.drawEllipse(QPoint(16, 16), radius, radius);
            p.end();
            dot.setDevicePixelRatio(2);
            auto *button = option(QString("线宽 %1").arg(size), QIcon(dot));
            widths.append({size, button});
            connect(button, &QToolButton::clicked, this, [this, size] {
                s.strokeWidth = size;
                s.refresh();
            });
        }
        const QList<QPair<QString, QColor>> swatches = {{"红色", QColor("#f04445")}, {"橙色", QColor("#ff9c35")},
                                                        {"绿色", QColor("#19a967")}, {"蓝色", QColor("#347eff")},
                                                        {"白色", Qt::white},         {"黑色", QColor("#16181d")}};
        for (const auto &swatch : swatches)
        {
            auto *button = option(swatch.first, icon(Tool::Color, swatch.second));
            colors.append({swatch.second, button});
            connect(button, &QToolButton::clicked, this, [this, c = swatch.second] {
                s.color = c;
                s.refresh();
            });
        }
        options->adjustSize();
        options->hide();
    }

  public:
    Overlay(Session &state, MonitorTile monitor)
        : QWidget(nullptr, Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint), s(state), tile(monitor),
          selector(selectionCursor(!state.editing && !state.scrolling, monitor.screen->devicePixelRatio()))
    {
        setObjectName("captureOverlay");
        setAccessibleName(s.editing ? "截图选区" : s.scrolling ? "长截图选区" : "录屏选区");
        setScreen(tile.screen);
        setGeometry(tile.screen->geometry());
        setCursor(selector);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }
    const QRect &monitor() const
    {
        return tile.physical;
    }
    void sync()
    {
        if (s.editing && this == s.barOwner && s.gesture == Gesture::None && !s.targeting && !s.selection.isEmpty())
        {
            if (!bar)
                createBar();
            if (timingRow && s.timingOpen)
                updateTimingControls();
            if (timingRow && timingRow->isHidden() == s.timingOpen)
            {
                timingRow->setVisible(s.timingOpen);
                bar->layout()->activate();
                bar->adjustSize();
            }
            for (const auto &button : buttons)
                if (button.second->isCheckable())
                    button.second->setChecked(button.first == Tool::Timing ? s.timingOpen : button.first == s.tool);
            for (const auto &entry : widths)
                entry.second->setChecked(entry.first == s.strokeWidth);
            for (const auto &entry : colors)
            {
                entry.second->setChecked(entry.first == s.color);
                entry.second->setVisible(s.tool != Tool::Mosaic);
            }
            options->adjustSize();
            undoButton->setEnabled(!s.strokes.isEmpty());
            const QRectF r = local(s.selection.intersected(tile.physical));
            const bool wantOptions = s.tool != Tool::Select && !s.timingOpen;
            constexpr int margin = 8, gap = 8, optionsGap = 4;
            const int extra = wantOptions ? options->height() + optionsGap : 0;
            const int below = qCeil(r.bottom()) + gap;
            const int above = qFloor(r.top()) - gap - bar->height();
            const bool optionsAbove = below + bar->height() + extra > height() - margin;
            int y = below;
            if (optionsAbove)
                y = above >= margin + extra ? above : qCeil(r.bottom()) - bar->height() - gap;
            const int minY = margin + (optionsAbove ? extra : 0);
            const int maxY = height() - margin - bar->height() - (optionsAbove ? 0 : extra);
            y = qBound(minY, y, qMax(minY, maxY));
            const int x = qRound(r.center().x() - bar->width()/2.);
            bar->move(qBound(margin, x, qMax(margin, width() - margin - bar->width())), y);
            bar->show();
            bar->raise();
            if (wantOptions)
            {
                auto selected = std::find_if(buttons.cbegin(), buttons.cend(),
                                             [this](const auto &item) { return item.first == s.tool; });
                const int ox = selected == buttons.cend() ? bar->x() : selected->second->mapTo(this, QPoint()).x() - 5;
                options->move(qBound(margin, ox, qMax(margin, width() - margin - options->width())),
                              optionsAbove ? y - options->height() - optionsGap : y + bar->height() + optionsGap);
                options->show();
                options->raise();
            }
            else
                options->hide();
        }
        else if (bar)
        {
            bar->hide();
            options->hide();
        }
        update();
    }
    void paintOutline(QPainter &p, QRectF area) const
    {
        const bool recording = !s.editing && !s.scrolling;
        const PanelStyle::ThemeTokens &t = PanelStyle::tokens();
        const QColor ink(recording ? t.selectionRecordingInk : t.selectionInk);
        const QColor shadow(t.selectionShadow);
        const QRectF line = area.adjusted(1.5, 1.5, -1.5, -1.5);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(Qt::NoBrush);
        if (line.isEmpty())
        {
            p.setPen(ink);
            p.drawRect(area);
            return;
        }
        p.setPen(QPen(shadow, 3, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(line);
        p.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(line);

        const qreal length = qMin(14.0, qMin(line.width(), line.height()) / 3);
        QPainterPath corners;
        for (const int x : {-1, 1})
            for (const int y : {-1, 1})
            {
                const QPointF at(x > 0 ? line.left() : line.right(), y > 0 ? line.top() : line.bottom());
                corners.moveTo(at + QPointF(length * x, 0));
                corners.lineTo(at);
                corners.lineTo(at + QPointF(0, length * y));
            }
        p.setPen(QPen(ink, 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(corners);

        if ((s.editing || s.recordingRegionChanged) && !s.targeting && s.gesture != Gesture::Select &&
            s.tool == Tool::Select)
        {
            const QRectF grips = area.adjusted(4, 4, -4, -4);
            if (grips.width() < 10 || grips.height() < 10)
                return;
            p.setPen(QPen(shadow, 1.25));
            p.setBrush(Qt::white);
            for (auto x : {grips.left(), grips.center().x(), grips.right()})
                for (auto y : {grips.top(), grips.center().y(), grips.bottom()})
                    if (x != grips.center().x() || y != grips.center().y())
                        p.drawEllipse(QPointF(x, y), 3.2, 3.2);
        }
    }
    void paintBadge(QPainter &p, QRect box, const QString &text) const
    {
        const PanelStyle::ThemeTokens &t = PanelStyle::tokens();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(t.overlayBorder);
        p.setBrush(t.overlayBadge);
        p.drawRoundedRect(box, 7, 7);
        p.setPen(t.overlayBadgeInk);
        p.drawText(box, Qt::AlignCenter, text);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.drawImage(rect(), s.frame.image, tile.physical.translated(-s.frame.bounds.topLeft()));
        p.fillRect(rect(), selectionShade);
        const QRect current = s.targeting ? s.target : s.selection;
        const QRect visible = current.intersected(tile.physical);
        QRect badge;
        if (!visible.isEmpty())
        {
            p.drawImage(local(visible), s.frame.image, visible.translated(-s.frame.bounds.topLeft()));
            if (!s.strokes.isEmpty() || s.gesture == Gesture::Draw)
            {
                p.save();
                p.scale(qreal(width()) / tile.physical.width(), qreal(height()) / tile.physical.height());
                p.translate(-tile.physical.topLeft());
                p.setClipRect(visible);
                p.setRenderHint(QPainter::Antialiasing);
                for (const auto &stroke : s.strokes)
                    paintStroke(p, stroke, s.frame, s.mosaicLevels);
                if (s.gesture == Gesture::Draw)
                    paintStroke(p, s.live, s.frame, s.mosaicLevels);
                p.restore();
            }
            const QRectF r = local(current);
            paintOutline(p, r);
            if (tile.physical.contains(current.topLeft()))
            {
                const QString kind = s.targeting ? (s.targetIsWindow ? "窗口" : "屏幕") : "选区";
                const QString label = QString("%1  %2 × %3").arg(kind).arg(current.width()).arg(current.height());
                badge = QRect(0, 0, p.fontMetrics().horizontalAdvance(label) + 20, p.fontMetrics().height() + 10);
                const int above = qFloor(r.top()) - badge.height() - 7;
                badge.moveTopLeft({qBound(8, qFloor(r.left()), qMax(8, width() - badge.width() - 8)),
                                   above >= 8 ? above : qCeil(r.top()) + 8});
                paintBadge(p, badge, label);
            }
        }
        if ((s.targeting || current.isEmpty()) && s.gesture == Gesture::None &&
            tile.physical.contains(current.isEmpty() ? s.pointer : current.topLeft()))
        {
            const QString hint = p.fontMetrics().elidedText(s.selectionHint, Qt::ElideRight, qMax(0, width() - 36));
            QRect hintBox(0, 0, p.fontMetrics().horizontalAdvance(hint) + 20, p.fontMetrics().height() + 10);
            hintBox.moveTopRight({width() - 9, 8});
            if (hintBox.intersects(badge))
                hintBox.moveTop(hintBox.bottom() + 8);
            paintBadge(p, hintBox, hint);
        }
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::RightButton)
        {
            s.finish(false);
            return;
        }
        if (event->button() != Qt::LeftButton || s.gesture != Gesture::None)
            return;
        s.finishText();
        const QPoint where = bounded(physical(event), s.frame.bounds);
        s.anchor = where;
        s.originalRect = s.selection;
        if (s.targeting)
        {
            s.updateTarget(where);
            s.gesture = Gesture::Pending;
        }
        else if (s.selection.isEmpty())
        {
            s.gesture = Gesture::Select;
            s.selection = QRect(where, QSize(1, 1));
        }
        else if (s.tool == Tool::Select && (s.edges = hitEdges(where)) != Qt::Edges{})
        {
            s.gesture = Gesture::Resize;
        }
        else if (s.selection.contains(where) && s.tool == Tool::Select)
        {
            s.gesture = Gesture::Move;
        }
        else if (!s.selection.contains(where))
        {
            return;
        }
        else if (s.tool == Tool::Sequence)
        {
            const int seq = 1 + int(std::count_if(s.strokes.cbegin(), s.strokes.cend(),
                                                  [](const Stroke &m) { return m.tool == Tool::Sequence; }));
            s.strokes.append({Tool::Sequence, where, where, {}, s.color, penWidth(), QString::number(seq)});
            s.refresh();
            return;
        }
        else if (s.tool == Tool::Text)
        {
            startText(where);
            return;
        }
        else
        {
            s.gesture = Gesture::Draw;
            s.live = {s.tool, where, where, {where}, s.color, penWidth(), {}};
        }
        setFocus();
        grabMouse();
        s.refresh();
    }
    bool nativeEvent(const QByteArray &type, void *message, qintptr *result) override
    {
        const auto *msg = static_cast<MSG *>(message);
        if (msg->message == WM_LBUTTONDOWN || msg->message == WM_LBUTTONUP)
        {
            // Preserve the physical endpoints from the message itself. Logical
            // Qt positions may already be rounded at fractional monitor scales.
            POINT pt{static_cast<short>(LOWORD(msg->lParam)), static_cast<short>(HIWORD(msg->lParam))};
            if (ClientToScreen(msg->hwnd, &pt))
                (msg->message == WM_LBUTTONDOWN ? pressPixel : releasePixel) = QPoint(pt.x, pt.y);
        }
        return QWidget::nativeEvent(type, message, result);
    }
    void updateGesture(QPoint where)
    {
        where = bounded(where, s.frame.bounds);
        if (s.gesture == Gesture::Pending)
        {
            const int dragDistance = qMax(2, qRound(QApplication::startDragDistance() * devicePixelRatioF()));
            if ((where - s.anchor).manhattanLength() < dragDistance)
                return;
            s.targeting = false;
            s.target = {};
            s.gesture = Gesture::Select;
        }
        if (s.gesture == Gesture::Select)
            s.selection = QRect(s.anchor, where).normalized();
        if (s.gesture == Gesture::Resize)
        {
            QRect r = s.originalRect;
            if (s.edges.testFlag(Qt::LeftEdge))
                r.setLeft(qMin(where.x(), r.right() - 1));
            if (s.edges.testFlag(Qt::RightEdge))
                r.setRight(qMax(where.x(), r.left() + 1));
            if (s.edges.testFlag(Qt::TopEdge))
                r.setTop(qMin(where.y(), r.bottom() - 1));
            if (s.edges.testFlag(Qt::BottomEdge))
                r.setBottom(qMax(where.y(), r.top() + 1));
            s.selection = r.intersected(s.frame.bounds);
        }
        if (s.gesture == Gesture::Move)
        {
            QPoint dest = s.originalRect.topLeft() + where - s.anchor;
            const auto b = s.frame.bounds;
            dest = bounded(dest, QRect(b.topLeft(), b.bottomRight() - QPoint(s.originalRect.width() - 1,
                                                                             s.originalRect.height() - 1)));
            const QPoint delta = dest - s.selection.topLeft();
            s.selection.moveTopLeft(dest);
            for (auto &stroke : s.strokes)
            {
                stroke.first += delta;
                stroke.last += delta;
                stroke.trail.translate(delta);
            }
        }
        if (s.gesture == Gesture::Draw)
        {
            s.live.last = bounded(where, s.selection);
            if ((s.live.tool == Tool::Pen || s.live.tool == Tool::Mosaic) && s.live.trail.last() != s.live.last)
                s.live.trail.append(s.live.last);
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        const auto pt = physical(e);
        if (s.gesture != Gesture::None)
        {
            updateGesture(pt);
            if (s.gesture != Gesture::Pending)
                s.refresh();
            return;
        }
        if (s.targeting)
        {
            POINT native{};
            s.updateTarget(e->spontaneous() && GetCursorPos(&native) ? QPoint(native.x, native.y) : pt);
            setCursor(selector);
            return;
        }
        if (s.tool == Tool::Mosaic && s.selection.contains(pt))
        {
            const int radius = qMax(2, qRound(qMax(7, penWidth() * 4) * double(width()) / tile.physical.width()));
            if (cursorBrushRadius != radius)
            {
                cursorBrushRadius = radius;
                QPixmap shape(radius * 2 + 5, radius * 2 + 5);
                shape.fill(Qt::transparent);
                QPainter p(&shape);
                p.setRenderHint(QPainter::Antialiasing);
                const QRectF circle(2, 2, radius * 2, radius * 2);
                p.setPen(QPen(PanelStyle::tokens().cursorShadow, 3));
                p.drawEllipse(circle);
                p.setPen(QPen(Qt::white, 1));
                p.drawEllipse(circle);
                p.end();
                brushCursor = QCursor(shape, radius + 2, radius + 2);
            }
            setCursor(brushCursor);
            return;
        }
        Qt::CursorShape cursor = Qt::CrossCursor;
        if (!s.selection.isEmpty() && s.tool == Tool::Select)
        {
            const auto sides = hitEdges(pt);
            if (sides == (Qt::LeftEdge | Qt::TopEdge) || sides == (Qt::RightEdge | Qt::BottomEdge))
                cursor = Qt::SizeFDiagCursor;
            else if (sides == (Qt::LeftEdge | Qt::BottomEdge) || sides == (Qt::RightEdge | Qt::TopEdge))
                cursor = Qt::SizeBDiagCursor;
            else if (sides & (Qt::LeftEdge | Qt::RightEdge))
                cursor = Qt::SizeHorCursor;
            else if (sides & (Qt::TopEdge | Qt::BottomEdge))
                cursor = Qt::SizeVerCursor;
            else if (s.selection.contains(pt))
                cursor = Qt::SizeAllCursor;
        }
        setCursor(cursor == Qt::CrossCursor ? selector : QCursor(cursor));
    }
    void confirmSelection()
    {
        if (s.targeting)
        {
            s.selection = s.target;
            s.targeting = s.selection.isEmpty();
        }
        if (!s.editing && !s.selection.isEmpty())
        {
            if (s.recordingRegionChanged)
            {
                s.refresh();
                s.recordingRegionChanged(s.selection);
                return;
            }
            if (!s.scrolling || validLongShotRegion(s.selection))
            {
                s.finish(true);
                return;
            }
            s.selection = {};
            s.targeting = true;
            s.selectionHint = "选区至少 40 × 80 像素，最多 4000 万像素 · 请重新选窗或框选";
            s.updateTarget(s.pointer);
        }
        s.placeBar();
        s.refresh();
        if (s.barOwner && s.barOwner != this)
        {
            s.barOwner->activateWindow();
            s.barOwner->setFocus();
        }
        if (s.extractOnConfirm && s.barOwner && !s.selection.isEmpty())
        {
            s.extractOnConfirm = false;
            s.barOwner->action(Tool::Ocr);
        }
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton || s.gesture == Gesture::None)
            return;
        const QPoint where = physical(e);
        updateGesture(where);
        const bool emptyDrag = s.gesture == Gesture::Select && (s.selection.width() < 2 || s.selection.height() < 2);
        if (s.gesture == Gesture::Select)
            s.pointer = where;
        if (emptyDrag)
            s.selection = {};
        if (s.gesture == Gesture::Draw &&
            (s.live.first != s.live.last || s.live.tool == Tool::Pen || s.live.tool == Tool::Mosaic))
            s.strokes.append(std::move(s.live));
        s.gesture = Gesture::None;
        if (QWidget::mouseGrabber() == this)
            releaseMouse();
        if (emptyDrag)
        {
            s.targeting = true;
            s.updateTarget(where);
            return;
        }
        confirmSelection();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (s.editing && event->button() == Qt::LeftButton && s.tool == Tool::Select &&
            s.selection.contains(physical(event)))
            copy();
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape)
        {
            s.finish(false);
            return;
        }
        if (s.gesture != Gesture::None)
            return;
        const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
        if (s.targeting && enter)
        {
            confirmSelection();
            return;
        }
        if (!s.editing || s.selection.isEmpty())
            return;
        if (enter && timingButton)
        {
            auto *button = qobject_cast<QToolButton *>(focusWidget());
            if (button && (button == timingButton || timingRow->isAncestorOf(button)))
            {
                button->click();
                return;
            }
            if (timingRow->isAncestorOf(focusWidget()))
                return;
        }
        if (e->matches(QKeySequence::Undo))
            s.undo();
        else if (e->matches(QKeySequence::Save))
            save();
        else if (e->matches(QKeySequence::Copy) || enter)
            copy();
    }
    void closeEvent(QCloseEvent *e) override
    {
        s.finish(false);
        e->accept();
    }
};

void Session::beginTargeting()
{
    targeting = true;
    if (frame.foregroundWindow.isEmpty())
        updateTarget(pointer);
    else
    {
        target = frame.foregroundWindow;
        targetIsWindow = true;
    }
}
void Session::updateTarget(QPoint point)
{
    if (point == pointer && !target.isEmpty())
        return;
    pointer = point;
    QRect next;
    const auto window = std::find_if(frame.windows.cbegin(), frame.windows.cend(),
                                     [point](const DesktopWindow &entry) { return entry.bounds.contains(point); });
    const bool isWindow = window != frame.windows.cend();
    if (isWindow)
        next = window->bounds;
    else
        for (const auto &tile : frame.monitors)
            if (tile.physical.contains(point))
            {
                next = tile.physical;
                break;
            }
    if (!target.isEmpty() && target == next && targetIsWindow == isWindow)
        return;
    target = next;
    targetIsWindow = isWindow;
    refresh();
}
void Session::finishText()
{
    if (!editor)
        return;
    auto *line = editor.data();
    editor.clear();
    if (!line->text().isEmpty())
        strokes.append({Tool::Text, textPoint, textPoint, {}, color, textWidth, line->text()});
    line->hide();
    line->deleteLater();
    refresh();
}
void Session::refresh()
{
    for (auto *view : views)
        view->sync();
}
void Session::placeBar()
{
    barOwner = nullptr;
    qint64 largest = 0;
    for (auto *view : views)
    {
        const auto visible = selection.intersected(view->monitor());
        if (visible.isEmpty())
            continue;
        if (view->monitor().contains(selection.bottomRight()))
        {
            barOwner = view;
            break;
        }
        const qint64 area = qint64(visible.width()) * visible.height();
        if (area > largest)
        {
            largest = area;
            barOwner = view;
        }
    }
}
void Session::undo()
{
    finishText();
    if (!strokes.isEmpty())
        strokes.removeLast();
    refresh();
}
void Session::finish(bool accept)
{
    if (exiting)
        return;
    exiting = true;
    accepted = accept;
    loop.quit();
}
QImage Session::result() const
{
    if (strokes.isEmpty() && selection == frame.bounds)
        return frame.image;
    QImage out = frame.image.copy(selection.translated(-frame.bounds.topLeft()));
    if (strokes.isEmpty() || out.isNull())
        return out;
    QPainter p(&out);
    p.translate(-selection.topLeft());
    p.setRenderHint(QPainter::Antialiasing);
    for (const auto &stroke : strokes)
        paintStroke(p, stroke, frame, mosaicLevels);
    return out;
}
void run(Session &s)
{
    if (s.frame.monitors.isEmpty())
        return;
    POINT cursor{};
    s.pointer = GetCursorPos(&cursor) ? QPoint(cursor.x, cursor.y) : s.frame.monitors.first().physical.center();
    if (s.selection.isEmpty())
        s.beginTargeting();
    Overlay *pointerView = nullptr;
    for (const auto &tile : s.frame.monitors)
    {
        auto *v = new Overlay(s, tile);
        s.views << v;
        if (tile.physical.contains(s.pointer))
            pointerView = v;
        v->showFullScreen();
    }
    s.placeBar();
    s.refresh();
    auto *active = s.barOwner ? s.barOwner : (pointerView ? pointerView : s.views.first());
    active->activateWindow();
    active->setFocus();
    // A changed monitor map invalidates the frozen coordinate space.
    QObject guard;
    for (const auto &tile : s.frame.monitors)
        QObject::connect(tile.screen, &QScreen::geometryChanged, &guard, [&s] { s.finish(false); });
    QObject::connect(qApp, &QGuiApplication::screenRemoved, &guard, [&s] { s.finish(false); });
    QObject::connect(qApp, &QGuiApplication::screenAdded, &guard, [&s] { s.finish(false); });
    if (!s.exiting)
        s.loop.exec();
    if (s.editor)
    {
        s.editor->blockSignals(true);
        s.editor.clear();
    }
    while (!s.views.isEmpty())
        delete s.views.takeLast();
}
} // namespace

std::optional<QRect> pickRegion(const DesktopFrame &frame, const QString &hint)
{
    Session session(frame, false, {});
    if (!hint.isEmpty())
        session.selectionHint = hint;
    run(session);
    if (session.accepted)
        return session.selection;
    return {};
}

std::optional<PreparedRecordingRegion> prepareRecordingRegion(const DesktopFrame &frame, RecordHud &hud,
                                                             bool speaker, bool microphone, const QString &resolution)
{
    Session session(frame, false, {});
    std::optional<PreparedRecordingRegion> prepared;
    session.recordingRegionChanged = [&](const QRect &area) {
        const auto size = recordResolution(resolution).encodedSize(area.size());
        if (hud.preparing())
        {
            hud.updatePreparationRegion(area, size);
            return;
        }
        hud.prepare(area, speaker, microphone,
            [&](RecordingOptions options) {
                prepared = PreparedRecordingRegion{session.selection, options};
                session.finish(true);
            }, [&] { session.finish(false); }, size, {}, [&] {
                for (auto *view : session.views)
                    view->hide();
            });
    };
    run(session);
    if (hud.preparing())
        hud.cancelPreparation();
    return prepared;
}

std::optional<TimedScreenshotSelection> captureScreenshot(
    const DesktopFrame &frame, const QString &outputDirectory, bool fullScreen, bool scrolling,
    ExtractScreenshotText extractText, const QRect &initialRegion,
    const std::optional<TimedScreenshotOptions> &timing, CaptureStart start)
{
    if (!extractText)
        extractText = [](QImage image, QWidget &owner) { ScreenshotOcrDialog(std::move(image), &owner).exec(); };
    if (scrolling)
    {
        Session session(frame, false, {});
        session.scrolling = true;
        session.selectionHint = "单击或 Enter 选窗 · 拖动框选滚动内容 · Esc 退出";
        run(session);
        if (session.accepted)
            runLongShot(frame, session.selection, outputDirectory, {}, extractText);
        return {};
    }
    Session session(frame, true, outputDirectory, extractText);
    session.timing = timing;
    session.timingOpen = timing.has_value() && start == CaptureStart::Timing;
    session.extractOnConfirm = start == CaptureStart::ExtractText;
    if (session.extractOnConfirm)
        session.selectionHint = "单击或 Enter 选窗 · 拖动框选文字 · Esc 退出";
    if (!initialRegion.isEmpty())
        session.selection = initialRegion.intersected(frame.bounds);
    else if (fullScreen)
        session.selection = frame.bounds;
    run(session);
    if (session.timedSelection)
        return session.timedSelection;
    if (session.scrolling && session.accepted)
    {
        runLongShot(frame, session.selection, outputDirectory,
                    [&frame, selection = session.selection, strokes = session.strokes,
                     levels = session.mosaicLevels](QPainter &p) mutable {
                        p.setClipRect(QRect(QPoint(), selection.size()));
                        p.translate(-selection.topLeft());
                        p.setRenderHint(QPainter::Antialiasing);
                        for (const auto &stroke : strokes)
                            paintStroke(p, stroke, frame, levels);
                    }, extractText);
    }
    return {};
}
