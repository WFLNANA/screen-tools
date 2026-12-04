#include "longshot.h"
#include "scrollstitch.h"
#include "ui/panelstyle.h"
#include <atomic>
#include <dwmapi.h>
#include <limits>
#include <memory>
#include <vector>
#include <windows.h>

namespace
{
class LivePreview final : public QAbstractScrollArea
{
    const StitchedImage &stitch;
    std::function<void(QPainter &)> annotate;
    bool overview = false;
    qreal scale() const
    {
        const QSize available = maximumViewportSize().expandedTo(QSize(1, 1));
        const qreal fitWidth = available.width() / qreal(stitch.width());
        const qreal fitHeight = available.height() / qreal(stitch.height());
        // Measure both modes without depending on the currently visible scrollbar.
        const int gutter = verticalScrollBar()->sizeHint().width();
        const qreal scrollWidth = qMax(1, available.width() - gutter) / qreal(stitch.width());
        return !overview && scrollWidth > fitHeight ? scrollWidth : qMin(fitWidth, fitHeight);
    }
    int liveValue = 0, previousFirst = 0;
    void layoutImage(bool follow)
    {
        auto *sb = verticalScrollBar();
        const auto ratio = scale();
        const int oldValue = sb->value();
        const int h = qRound(stitch.height() * ratio);
        sb->setPageStep(viewport()->height());
        sb->setSingleStep(28);
        sb->setRange(0, overview ? 0 : qMax(0, h - viewport()->height()));
        const int travel = stitch.height() - stitch.viewportHeight();
        liveValue = travel > 0 ? qRound(double(sb->maximum()) * stitch.viewportTop() / travel) : sb->maximum();
        sb->setValue(follow ? liveValue : oldValue + qRound((previousFirst - stitch.firstRow()) * ratio));
        previousFirst = stitch.firstRow();
        viewport()->update();
    }

  public:
    LivePreview(const StitchedImage &source, const std::function<void(QPainter &)> &overlay)
        : stitch(source), annotate(overlay)
    {
        setObjectName("longPreview");
        setAccessibleName("长截图实时预览");
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setFrameShape(QFrame::NoFrame);
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        viewport()->setAutoFillBackground(false);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleDescription("可在此滚动查看已拼接的内容。切换回跟随拼接可返回当前滚动位置。");
    }
    void imageChanged()
    {
        auto *sb = verticalScrollBar();
        const bool follow = qAbs(liveValue - sb->value()) <= 2;
        layoutImage(follow);
    }
    void setOverview(bool on)
    {
        overview = on;
        layoutImage(true);
    }

  protected:
    void resizeEvent(QResizeEvent *ev) override
    {
        QAbstractScrollArea::resizeEvent(ev);
        imageChanged();
    }
    void scrollContentsBy(int, int) override
    {
        viewport()->update();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(viewport());
        const qreal ratio = scale();
        const int offset = verticalScrollBar()->value();
        const qreal x = (viewport()->width() - stitch.width() * ratio) / 2;
        const qreal y = -offset;
        p.translate(x, y);
        p.scale(ratio, ratio);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        stitch.paint(p, qMax(0, qFloor(-y / ratio)), qCeil((viewport()->height() - y) / ratio), true);
        if (annotate)
        {
            p.save();
            p.translate(0, -stitch.firstRow());
            annotate(p);
            p.restore();
        }
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_End)
        {
            verticalScrollBar()->setValue(verticalScrollBar()->maximum());
            e->accept();
            return;
        }
        if (e->key() == Qt::Key_Home)
        {
            verticalScrollBar()->setValue(0);
            e->accept();
            return;
        }
        QAbstractScrollArea::keyPressEvent(e);
    }
};
class PreviewTitle final : public QLabel
{
  public:
    using QLabel::QLabel;

  protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && window()->windowHandle())
            window()->windowHandle()->startSystemMove();
    }
};
// Capture only the selected physical pixels, including regions crossing monitor boundaries.
class RegionReader
{
    const QRect region;
    HDC screen = nullptr, memory = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ original = nullptr;
    void *bits = nullptr;

  public:
    explicit RegionReader(QRect area) : region(area)
    {
        screen = GetDC(nullptr);
        if (!screen)
            return;
        memory = CreateCompatibleDC(screen);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = region.width();
        info.bmiHeader.biHeight = -region.height();
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (memory && bitmap)
            original = SelectObject(memory, bitmap);
    }
    ~RegionReader()
    {
        if (original)
            SelectObject(memory, original);
        if (bitmap)
            DeleteObject(bitmap);
        if (memory)
            DeleteDC(memory);
        if (screen)
            ReleaseDC(nullptr, screen);
    }
    QImage read()
    {
        if (!original || !BitBlt(memory, 0, 0, region.width(), region.height(), screen, region.x(), region.y(),
                                 SRCCOPY | CAPTUREBLT))
            return {};
        GdiFlush();
        return QImage(static_cast<const uchar *>(bits), region.width(), region.height(), region.width() * 4,
                      QImage::Format_RGB32);
    }
};

struct CaptureUpdate
{
    Match state;
    StitchedImage canvas;
};

class CaptureWorker final : public QObject
{
    const QRect region;
    StitchedImage canvas;
    ScrollMatcher matcher;
    std::unique_ptr<RegionReader> reader;

  public:
    CaptureWorker(QRect area, const StitchedImage &initial, const QImage &frame)
        : region(area), canvas(initial), matcher(frame) {}
    CaptureUpdate capture(const std::optional<QImage> &supplied)
    {
        if (!supplied && !reader)
            reader = std::make_unique<RegionReader>(region);
        const QImage frame = supplied ? *supplied : reader->read();
        const Match state = matcher.append(canvas, frame);
        if (!supplied && state == Match::ReadFailed)
            reader.reset();
        return {state, canvas};
    }
};
QRect windowPixels(HWND h)
{
    RECT r{};
    GetWindowRect(h, &r);
    return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
}

class SelectionSurface final : public QWidget
{
    const QColor color;

  public:
    SelectionSurface(QColor fill, const char *name, QScreen *screen)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                               Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput |
                               Qt::NoDropShadowWindowHint), color(fill)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setObjectName(name);
        setScreen(screen);
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), color);
    }
};

class SelectionOverlay
{
    std::vector<std::unique_ptr<SelectionSurface>> surfaces;

    void add(const MonitorTile &tile, QRect area, QColor color, const char *name)
    {
        area = area.intersected(tile.physical);
        if (area.isEmpty())
            return;
        auto surface = std::make_unique<SelectionSurface>(color, name, tile.screen);
        const auto hwnd = reinterpret_cast<HWND>(surface->winId());
        const auto position = [&] {
            SetWindowPos(hwnd, HWND_TOPMOST, area.x(), area.y(), area.width(), area.height(), SWP_NOACTIVATE);
        };
        position();
        surface->show();
        // Windows may adjust the first mapped bounds of a frameless tool window.
        position();
        surfaces.push_back(std::move(surface));
    }

  public:
    SelectionOverlay(const DesktopFrame &frame, QRect region)
    {
        // Split each display around the selection so no shade surface overlaps pixels read by BitBlt.
        for (const auto &tile : frame.monitors)
        {
            const QRect screen = tile.physical;
            const QRect hole = screen.intersected(region);
            if (hole.isEmpty())
            {
                add(tile, screen, selectionShade, "longShotShade");
                continue;
            }
            for (const QRect shade : {QRect(screen.left(), screen.top(), screen.width(), hole.top() - screen.top()),
                                      QRect(screen.left(), hole.bottom() + 1, screen.width(), screen.bottom() - hole.bottom()),
                                      QRect(screen.left(), hole.top(), hole.left() - screen.left(), hole.height()),
                                      QRect(hole.right() + 1, hole.top(), screen.right() - hole.right(), hole.height())})
                add(tile, shade, selectionShade, "longShotShade");
        }
        for (const auto &tile : frame.monitors)
        {
            const int line = qMax(2, qRound(2 * tile.screen->devicePixelRatio()));
            const QRect outer = region.adjusted(-line, -line, line, line);
            for (const QRect edge : {QRect(outer.left(), outer.top(), outer.width(), line),
                                     QRect(outer.left(), region.bottom() + 1, outer.width(), line),
                                     QRect(outer.left(), region.top(), line, region.height()),
                                     QRect(region.right() + 1, region.top(), line, region.height())})
                add(tile, edge, PanelStyle::tokens().overlayEdge, "longShotEdge");
        }
    }
};
} // namespace
bool validLongShotRegion(QRect region)
{
    return region.width() >= 40 && region.height() >= 80 && qint64(region.width()) * region.height() <= 40000000;
}
void runLongShot(const DesktopFrame &frame, QRect region, const QString &directory,
                 const std::function<void(QPainter &)> &annotate, const ExtractScreenshotText &extractText)
{
    if (!validLongShotRegion(region))
    {
        PanelStyle::information(nullptr, "长截图", "请选择至少 40 × 80 像素且小于 4000 万像素的滚动内容区域。");
        return;
    }
    const QImage first = frame.image.copy(region.translated(-frame.bounds.topLeft()));
    StitchedImage stitch(first);
    if (stitch.height() == 0)
    {
        PanelStyle::information(nullptr, "长截图", "内存不足，无法开始长截图。", QMessageBox::Warning);
        return;
    }
    QDialog bar(nullptr, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
    bar.setObjectName("longShotPanel");
    PanelStyle::roundWindow(bar, 12);
    bar.setWindowTitle("滚动长截图");
    bar.setAttribute(Qt::WA_ShowWithoutActivating);
    bar.setStyleSheet(PanelStyle::stylesheet());
    auto *col = new QVBoxLayout(&bar);
    col->setContentsMargins(12, 10, 12, 12);
    col->setSpacing(8);
    auto *titleRow = new QHBoxLayout;
    col->addLayout(titleRow);
    auto *title = new PreviewTitle("长截图预览");
    title->setObjectName("section");
    titleRow->addWidget(title, 1);
    auto *close = new QToolButton;
    close->setObjectName("closeWindow");
    close->setIcon(PanelStyle::icon(PanelStyle::Glyph::Close, false, bar.palette().color(QPalette::Text)));
    close->setAccessibleName("取消长截图");
    close->setFixedSize(28, 24);
    titleRow->addWidget(close);
    QObject::connect(close, &QToolButton::clicked, &bar, &QDialog::reject);
    auto *preview = new LivePreview(stitch, annotate);
    QScreen *target = QGuiApplication::primaryScreen();
    for (const auto &t : frame.monitors)
        if (t.physical.contains(region.center()))
        {
            target = t.screen;
            break;
        }
    bar.setScreen(target);
    const QSize space = target->availableGeometry().size();
    bar.setFixedWidth(qMin(324, space.width()));
    const int previewWidth = qMax(1, bar.width() - col->contentsMargins().left() - col->contentsMargins().right());
    const int maxPreviewHeight = qMax(80, qMin(372, space.height() - (extractText ? 206 : 170)));
    preview->setFixedHeight(qBound(1, qRound(previewWidth * qreal(region.height()) / region.width()), maxPreviewHeight));
    col->addWidget(preview);
    auto *details = new QHBoxLayout;
    col->addLayout(details);
    auto *summary = new QLabel;
    summary->setObjectName("muted");
    details->addWidget(summary, 1);
    auto *direction = PanelStyle::choiceBox();
    direction->setAccessibleName("自动滚动方向");
    direction->addItems({"向下", "向上"});
    direction->setMinimumWidth(78);
    details->addWidget(direction);
    auto *fit = new QPushButton("查看全图");
    fit->setCheckable(true);
    fit->setAccessibleName("查看全图");
    details->addWidget(fit);
    QObject::connect(fit, &QPushButton::toggled, &bar, [&](bool on) {
        preview->setOverview(on);
        fit->setText(on ? "跟随拼接" : "查看全图");
        fit->setAccessibleName(fit->text());
    });
    auto *hint = new QLabel("在选区内向上或向下滚动，自动拼接");
    hint->setWordWrap(true);
    hint->setObjectName("muted");
    hint->setMinimumHeight(34);
    col->addWidget(hint);
    auto *row = new QHBoxLayout;
    col->addLayout(row);
    auto *autoScroll = new QPushButton("自动滚动");
    autoScroll->setCheckable(true);
    row->addWidget(autoScroll);
    auto *copy = new QPushButton("复制长图");
    row->addWidget(copy);
    auto *save = new QPushButton("保存 PNG");
    save->setObjectName("accent");
    row->addWidget(save);
    QPushButton *ocr = nullptr;
    if (extractText)
    {
        ocr = new QPushButton("提取文字");
        ocr->setObjectName("longShotExtractText");
        col->addWidget(ocr, 0, Qt::AlignRight);
    }
    auto dimensions = [&] {
        summary->setText(QString("%1 × %2 px").arg(region.width()).arg(stitch.height()));
        preview->imageChanged();
    };
    dimensions();
    bar.adjustSize();
    HWND hwnd = reinterpret_cast<HWND>(bar.winId());
    MONITORINFO mon{};
    mon.cbSize = sizeof mon;
    POINT middle{region.center().x(), region.center().y()};
    GetMonitorInfoW(MonitorFromPoint(middle, MONITOR_DEFAULTTONEAREST), &mon);
    QRect box = windowPixels(hwnd),
          work(QPoint(mon.rcWork.left, mon.rcWork.top), QPoint(mon.rcWork.right - 1, mon.rcWork.bottom - 1));
    QPoint pos = work.topRight() - QPoint(box.width() + 8, -8);
    for (QPoint candidate :
         {QPoint(region.right() + 8, region.top()), QPoint(region.left() - box.width() - 8, region.top()),
          QPoint(region.left(), region.bottom() + 8), QPoint(region.left(), region.top() - box.height() - 8)})
    {
        candidate.setX(qBound(work.left(), candidate.x(), qMax(work.left(), work.right() - box.width() + 1)));
        candidate.setY(qBound(work.top(), candidate.y(), qMax(work.top(), work.bottom() - box.height() + 1)));
        if (!QRect(candidate, box.size()).intersects(region))
        {
            pos = candidate;
            break;
        }
    }
    SetWindowPos(hwnd, HWND_TOPMOST, pos.x(), pos.y(), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    SelectionOverlay selection(frame, region);
    bar.show();
    SetWindowPos(hwnd, HWND_TOPMOST, pos.x(), pos.y(), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    bool excluded = false;
    QTimer sample, wheel;
    HWND scrollWindow = nullptr;
    POINT scrollPoint = middle;
    int unchanged = 0;
    quint64 generation = 0;
    bool saving = false;
    std::atomic_bool cancelExport{false};
    QThread captureThread;
    auto *worker = new CaptureWorker(region, stitch, first);
    worker->moveToThread(&captureThread);
    QObject::connect(&captureThread, &QThread::finished, worker, &QObject::deleteLater);
    captureThread.start();
    QObject delivery;
    std::unique_ptr<RegionReader> fallbackReader;
    auto prepareCapture = [&]() -> std::optional<QImage> {
        const bool overlaps = windowPixels(hwnd).intersects(region);
        // Keep the separate preview visible to desktop sharing. Exclude it only
        // when it actually covers source pixels (also after a manual move).
        if (overlaps != excluded)
        {
            DWORD affinity = 0;
            if (SetWindowDisplayAffinity(hwnd, overlaps ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE))
                DwmFlush();
            excluded = GetWindowDisplayAffinity(hwnd, &affinity) && affinity == WDA_EXCLUDEFROMCAPTURE;
        }
        if (!overlaps || excluded)
            return std::nullopt;
        // Older desktop compositors require a brief hide. Restore the controls
        // before handing the pixels to the worker.
        ShowWindow(hwnd, SW_HIDE);
        auto restore = qScopeGuard([&] { ShowWindow(hwnd, SW_SHOWNOACTIVATE); });
        DwmFlush();
        if (!fallbackReader)
            fallbackReader = std::make_unique<RegionReader>(region);
        auto image = fallbackReader->read().copy();
        if (image.isNull())
            fallbackReader.reset();
        return image;
    };
    auto present = [&](CaptureUpdate update) {
        switch (update.state)
        {
        case Match::Added:
        case Match::Revisited:
            unchanged = 0;
            stitch = std::move(update.canvas);
            dimensions();
            hint->setText("已拼接，可继续向上或向下滚动");
            break;
        case Match::Unchanged:
            unchanged = qMin(unchanged + 1, 100);
            if (autoScroll->isChecked() && unchanged >= 45)
            {
                autoScroll->setChecked(false);
                hint->setText("画面未移动，可手动滚动或保存");
            }
            break;
        case Match::Unmatched:
            autoScroll->setChecked(false);
            hint->setText("未找到重叠，请滚回已有内容，再缓慢滚动");
            break;
        case Match::Limit:
            autoScroll->setChecked(false);
            hint->setText("已达长图尺寸上限，请保存");
            break;
        case Match::ReadFailed:
            autoScroll->setChecked(false);
            hint->setText("读取失败，可保存目前已拼接的部分");
            break;
        }
    };
    sample.setSingleShot(true);
    sample.setTimerType(Qt::PreciseTimer);
    QObject::connect(&sample, &QTimer::timeout, &bar, [&] {
        const auto supplied = prepareCapture();
        QMetaObject::invokeMethod(worker, [&, supplied, ticket = generation] {
            auto update = worker->capture(supplied);
            QMetaObject::invokeMethod(&delivery, [&, ticket, update = std::move(update)] {
                if (ticket != generation)
                    return;
                present(update);
                if (update.state != Match::Limit)
                    sample.start(unchanged > 12 && !autoScroll->isChecked() ? 65 : 30);
            }, Qt::QueuedConnection);
        }, Qt::QueuedConnection);
    });
    sample.start(0);
    QObject::connect(autoScroll, &QPushButton::toggled, &bar, [&](bool on) {
        unchanged = 0;
        autoScroll->setText(on ? "停止滚动" : "自动滚动");
        if (on)
        {
            scrollPoint = middle;
            const auto panel = windowPixels(hwnd);
            if (panel.contains(region.center()))
            {
                for (const auto pt : {region.topLeft(), region.bottomRight(), region.topRight(), region.bottomLeft()})
                    if (!panel.contains(pt))
                    {
                        scrollPoint = {pt.x(), pt.y()};
                        break;
                    }
            }
            scrollWindow = GetAncestor(WindowFromPoint(scrollPoint), GA_ROOT);
            wheel.start(260);
        }
        else
            wheel.stop();
    });
    QObject::connect(&wheel, &QTimer::timeout, &bar, [&] {
        HWND target = WindowFromPoint(scrollPoint);
        const int delta = direction->currentIndex() == 1 ? WHEEL_DELTA : -WHEEL_DELTA;
        if (!target || scrollWindow == hwnd || GetAncestor(target, GA_ROOT) != scrollWindow ||
            !PostMessageW(target, WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(scrollPoint.x, scrollPoint.y)))
        {
            autoScroll->setChecked(false);
            hint->setText("请将选区所在窗口置于前台，或手动向下滚动");
        }
    });
    enum class Output { Copy, Save, Text };
    auto finish = [&](Output output) {
        if (saving)
            return;
        const bool recognizing = output == Output::Text;
        const bool resumeScrolling = recognizing && wheel.isActive();
        const auto resumePreview = qScopeGuard([&] {
            if (recognizing && bar.isVisible())
            {
                sample.start(30);
                if (resumeScrolling)
                    wheel.start();
            }
        });
        sample.stop();
        if (recognizing)
            wheel.stop();
        else
            autoScroll->setChecked(false);
        DwmFlush();
        ++generation;
        auto supplied = prepareCapture();
        QMetaObject::invokeMethod(worker, [&] {
            const auto final = worker->capture(supplied);
            stitch = final.canvas;
        }, Qt::BlockingQueuedConnection);
        dimensions();
        if (output != Output::Save)
        {
            auto image = stitch.result();
            if (image.isNull())
            {
                if (!recognizing)
                    sample.start(65);
                hint->setText("内存不足，无法生成长图");
                return;
            }
            if (annotate)
            {
                QPainter p(&image);
                p.translate(0, -stitch.firstRow());
                annotate(p);
            }
            if (recognizing)
            {
                extractText(std::move(image), bar);
                return;
            }
            QGuiApplication::clipboard()->setImage(image);
            bar.accept();
            return;
        }
        QDir().mkpath(directory);
        QString name =
            QDir(directory).filePath("长截图_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + ".png");
        QFileDialog dialog(&bar, "保存长截图", name, "PNG 图片 (*.png)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix("png");
        QObject::connect(&bar, &QDialog::finished, &dialog, &QDialog::reject);
        const QString path = dialog.exec() == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString{};
        if (!bar.isVisible())
            return;
        if (path.isEmpty())
        {
            sample.start(30);
            return;
        }
        saving = true;
        save->setEnabled(false);
        copy->setEnabled(false);
        autoScroll->setEnabled(false);
        if (ocr)
            ocr->setEnabled(false);
        hint->setText("正在保存长截图…");
        // Give the encoder its own snapshot of the tiles and annotation cache.
        QMetaObject::invokeMethod(worker, [&, path, snapshot = stitch, paint = annotate] {
            QString error;
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly))
                error = file.errorString();
            else if (!snapshot.writePng(file, paint, cancelExport))
                error = file.error() == QFileDevice::NoError ? QStringLiteral("无法编码 PNG 图片。") : file.errorString();
            else if (!cancelExport && !file.commit())
                error = file.errorString();
            if (cancelExport)
                return;
            QMetaObject::invokeMethod(&delivery, [&, error] {
                if (error.isEmpty())
                {
                    bar.accept();
                    return;
                }
                PanelStyle::information(&bar, "保存失败", error, QMessageBox::Warning);
                saving = false;
                save->setEnabled(true);
                copy->setEnabled(true);
                autoScroll->setEnabled(true);
                if (ocr)
                    ocr->setEnabled(true);
                hint->setText("可继续滚动或重试保存");
                if (bar.isVisible())
                    sample.start(30);
            }, Qt::QueuedConnection);
        }, Qt::QueuedConnection);
    };
    QObject::connect(copy, &QPushButton::clicked, &bar, [&] { finish(Output::Copy); });
    QObject::connect(save, &QPushButton::clicked, &bar, [&] { finish(Output::Save); });
    if (ocr)
        QObject::connect(ocr, &QPushButton::clicked, &bar, [&] { finish(Output::Text); });
    QEventLoop loop;
    QObject::connect(&bar, &QDialog::finished, &loop, &QEventLoop::quit);
    for (const auto &tile : frame.monitors)
        QObject::connect(tile.screen, &QScreen::geometryChanged, &bar, &QDialog::reject);
    QObject::connect(qApp, &QGuiApplication::screenRemoved, &bar, &QDialog::reject);
    QObject::connect(qApp, &QGuiApplication::screenAdded, &bar, &QDialog::reject);
    loop.exec();
    cancelExport = true;
    ++generation;
    sample.stop();
    captureThread.quit();
    captureThread.wait();
}
