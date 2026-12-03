#include "capture/capture.h"
#include "capture/recordingregion.h"
#include "ui/panelstyle.h"
#include "recording/recordhud.h"
#include "plugins/screenshotocr.h"
#include "capture/scrollstitch.h"
#include <QColorSpace>
#include <QSaveFile>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <dwmapi.h>
#include <windows.h>

static void check(bool ok, const char *reason)
{
    if (!ok)
    {
        fprintf(stderr, "FAIL: %s\n", reason);
        std::exit(1);
    }
}
static void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
static bool samePixels(QImage actual, const QImage &expected)
{
    // WIC tags the PNG as sRGB. Retag the loaded image for a raw pixel comparison.
    actual.setColorSpace(expected.colorSpace());
    return actual == expected;
}
class Paper final : public QWidget
{
  public:
    QImage doc{1800, 2200, QImage::Format_RGB32};
    int offset = 0;
    int maxOffset = 180;
    int lastPainted = 0;
    int baseHeight = 0;
    QElapsedTimer sincePaint;
    QVector<qint64> previewDelays;
    Paper() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
    {
        QRandomGenerator rng(142);
        for (int y = 0; y < doc.height(); ++y)
        {
            auto *row = reinterpret_cast<QRgb *>(doc.scanLine(y));
            unsigned v = rng.generate() & 255;
            for (int x = 0; x < doc.width(); ++x)
                row[x] = qRgb((v + x) % 256, (v + x / 5) % 256, (v + x * 2) % 256);
        }
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.scale(1 / devicePixelRatioF(), 1 / devicePixelRatioF());
        p.drawImage(0, -offset, doc);
        if (offset != lastPainted)
        {
            lastPainted = offset;
            sincePaint.start();
        }
    }
    bool eventFilter(QObject *watched, QEvent *e) override
    {
        if (e->type() == QEvent::Paint && sincePaint.isValid())
        {
            const auto suffix = QString(" × %1 px").arg(baseHeight + offset);
            for (auto *label : static_cast<QWidget *>(watched)->window()->findChildren<QLabel *>())
                if (label->text().endsWith(suffix))
                {
                    previewDelays.append(sincePaint.elapsed());
                    sincePaint.invalidate();
                    break;
                }
        }
        return QWidget::eventFilter(watched, e);
    }
    void wheelEvent(QWheelEvent *e) override
    {
        if (e->angleDelta().y())
        {
            offset = qBound(0, offset + (e->angleDelta().y() < 0 ? 60 : -60), maxOffset);
            update();
        }
        e->accept();
    }
};
static QWidget *surface(QString name)
{
    for (auto *w : QApplication::topLevelWidgets())
        if (w->isVisible() && (w->objectName() == name || w->windowTitle() == name))
            return w;
    return nullptr;
}
static QAbstractButton *button(QWidget *parent, QString name)
{
    for (auto *b : parent->findChildren<QAbstractButton *>())
        if (b->isVisible() && (b->accessibleName() == name || b->text() == name))
            return b;
    check(false, "expected action missing");
    return nullptr;
}
static void mouse(QWidget *w, QEvent::Type type, QPoint where)
{
    QMouseEvent e(type, QPointF(w->mapFromGlobal(where)), QPointF(where),
                  type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                  type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
    QApplication::sendEvent(w, &e);
}
static void saveDialog(QString path)
{
    QTimer::singleShot(150, [path] {
        auto *d = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        check(d != nullptr, "save dialog");
        auto *name = d->findChild<QLineEdit *>("fileNameEdit");
        check(name, "file name editor");
        name->setText(QDir::toNativeSeparators(path));
        QMetaObject::invokeMethod(d, "accept", Qt::QueuedConnection);
    });
}
static QRect windowBounds(QWidget &window)
{
    RECT bounds{};
    check(SUCCEEDED(DwmGetWindowAttribute(reinterpret_cast<HWND>(window.winId()), DWMWA_EXTENDED_FRAME_BOUNDS,
                                          &bounds, sizeof bounds)), "visible window bounds");
    return {bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top};
}
static void checkWindowSelection(Paper &paper, const QString &directory)
{
    QWidget upper(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    upper.setStyleSheet("background:#9b7fd1;");
    upper.setAttribute(Qt::WA_ShowWithoutActivating);
    upper.setGeometry(QRect(paper.mapToGlobal(QPoint(235, 45)), QSize(260, 180)));
    upper.show();
    const auto lowerHandle = reinterpret_cast<HWND>(paper.winId());
    const auto upperHandle = reinterpret_cast<HWND>(upper.winId());
    SetForegroundWindow(lowerHandle);
    if (GetForegroundWindow() != lowerHandle)
    {
        QCursor::setPos(paper.mapToGlobal(QPoint(45, 105)));
        INPUT click[2]{};
        click[0].type = click[1].type = INPUT_MOUSE;
        click[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        click[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        check(SendInput(2, click, sizeof(INPUT)) == 2, "activate test window with a native click");
        wait(80);
    }
    SetWindowPos(upperHandle, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    const QPoint upperOnly = upper.mapToGlobal(QPoint(222, 80));
    const QPoint overlap = upper.mapToGlobal(QPoint(45, 80));
    QCursor::setPos(upperOnly);
    wait(150);
    DwmFlush();

    check(GetForegroundWindow() == lowerHandle, "foreground window known before opening the overlay");
    const auto frame = freezeDesktop();
    const QRect lowerBounds = windowBounds(paper).intersected(frame.bounds);
    const QRect upperBounds = windowBounds(upper).intersected(frame.bounds);
    auto overlay = [&] {
        auto *view = QApplication::widgetAt(overlap);
        check(view && view->window()->objectName() == "captureOverlay", "selection overlay is visible");
        return view->window();
    };
    auto enter = [&] {
        QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(overlay(), &key);
    };
    auto hoverOverlap = [&] {
        QCursor::setPos(overlap);
        auto *view = overlay();
        QMouseEvent move(QEvent::MouseMove, QPointF(view->mapFromGlobal(overlap)), QPointF(overlap),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view, &move);
    };
    QTimer::singleShot(125, enter);
    check(pickRegion(frame) == lowerBounds, "stationary cursor keeps the foreground window selected for recording");

    const QString path = QDir(directory).filePath("window.png");
    QTimer::singleShot(125, [&] {
        auto *view = overlay();
        auto brightness = [view, upperOnly] {
            const QPixmap preview = view->grab();
            const auto sample = QPointF(view->mapFromGlobal(upperOnly)) * preview.devicePixelRatio();
            return preview.toImage().pixelColor(sample.toPoint()).lightness();
        };
        const int dimmed = brightness();
        hoverOverlap();
        QTimer::singleShot(100, [&, view, brightness, dimmed] {
            check(brightness() > dimmed + 30, "hover previews the uppermost overlapping window before click");
            mouse(view, QEvent::MouseButtonPress, overlap);
            mouse(view, QEvent::MouseButtonRelease, overlap + QPoint(1, 1));
            auto *bar = view->findChild<QFrame *>("captureTools");
            check(bar && bar->isVisible() && view->rect().contains(bar->geometry()), "confirmed selection docks its toolbar");
            auto *adjust = button(bar, "调整选区");
            check(adjust->isChecked() && adjust->focusPolicy() == Qt::StrongFocus && !adjust->toolTip().isEmpty(),
                  "active selection tool has keyboard focus support and a tooltip");
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
            QApplication::sendEvent(view, &tab);
            check(adjust->hasFocus(), "Tab reaches the first command in the screenshot toolbar");
            QCursor::setPos(paper.mapToGlobal(QPoint(42, 125)));
            saveDialog(path);
            QKeyEvent save(QEvent::KeyPress, Qt::Key_S, Qt::ControlModifier);
            QApplication::sendEvent(adjust, &save);
        });
    });
    captureScreenshot(frame, directory);
    const auto expected = frame.image.copy(upperBounds.translated(-frame.bounds.topLeft()));
    check(QImage(path) == expected, "confirmed window screenshot preserves its exact desktop pixels");

    const QString longPath = QDir(directory).filePath("long-window.png");
    QTimer::singleShot(125, [&] {
        hoverOverlap();
        QTimer::singleShot(100, enter);
        QTimer::singleShot(280, [&] {
            auto *bar = surface("滚动长截图");
            auto *preview = bar ? bar->findChild<QAbstractScrollArea *>("longPreview") : nullptr;
            check(preview && preview->isVisible() && preview->verticalScrollBar()->maximum() == 0,
                  "window fits the initial long shot preview");
            const auto shown = preview->viewport()->grab().toImage();
            const QColor color = expected.pixelColor(expected.rect().center());
            const QPoint center = shown.rect().center();
            for (const QPoint point : {QPoint(2, center.y()), QPoint(shown.width() - 3, center.y()),
                                       QPoint(center.x(), 2), QPoint(center.x(), shown.height() - 3)})
            {
                const QColor actual = shown.pixelColor(point);
                if (actual != color)
                    fprintf(stderr, "preview %dx%d at (%d,%d): %s, expected %s for source %dx%d\n",
                            shown.width(), shown.height(), point.x(), point.y(), qPrintable(actual.name()),
                            qPrintable(color.name()), expected.width(), expected.height());
                check(actual == color, "initial long shot preview has no inset bands");
            }
            saveDialog(longPath);
            button(bar, "保存 PNG")->click();
        });
    });
    captureScreenshot(frame, directory, false, true);
    check(samePixels(QImage(longPath), expected), "long shot opens the hovered window and saves its exact pixels");
    upper.hide();
}
static void checkDocumentStitching()
{
    QImage document(1280, 2500, QImage::Format_RGB32);
    document.fill(Qt::white);
    {
        QPainter p(&document);
        p.setFont(QFont("Segoe UI", 12));
        for (int y = 28; y < document.height(); y += 29)
        {
            p.setPen(QColor("#293647"));
            p.drawText(22, y, QString("Project %1   ·   Weekly activity   /   Record %2").arg(y / 29).arg(y * 17));
            p.fillRect(460, y - 11, 30 + y % 189, 7, QColor("#649ac3"));
        }
    }
    auto frame = [&](int top, int h) {
        auto image = document.copy(0, top, document.width(), h);
        QPainter p(&image);
        p.fillRect(0, 0, image.width(), 32, QColor("#bad1e1"));
        p.fillRect(0, h - 29, image.width(), 29, QColor("#cdd4dd"));
        return image;
    };
    const auto initial = frame(420, 720);
    ScrollMatcher matcher(initial);
    StitchedImage stitched(initial);
    int low = 420, high = low;
    for (const auto top : {468, 536, 575, 500, 440, 388, 323, 255, 400, 560, 610, 698})
    {
        const auto img = frame(top, 720);
        check(matcher.append(stitched, img) == (top < low || top > high ? Match::Added : Match::Revisited),
              "signed displacement on text with sticky header and footer");
        low = qMin(low, top);
        high = qMax(high, top);
        check(matcher.append(stitched, img) == Match::Unchanged, "stationary frame deduplicated");
        check(stitched.height() == high + 720 - low, "revisiting retains document extent");
    }
    auto expected = stitched.result();
    check(expected == frame(low, high + 720 - low), "text page matches original with a single header and footer");

    const auto annotate = [](QPainter &p) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(190, 45, 64, 185), 15, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPoint(65, 12), QPoint(105, 585));
    };
    {
        QPainter p(&expected);
        p.translate(0, -stitched.firstRow());
        annotate(p);
    }
    QTemporaryDir output;
    check(output.isValid(), "create strip export directory");
    QSaveFile png(output.filePath("annotated.png"));
    const std::atomic_bool canceled{false};
    check(png.open(QIODevice::WriteOnly) && stitched.writePng(png, annotate, canceled) && png.commit(),
          "save the annotated stitch in strips");
    check(samePixels(QImage(png.fileName()), expected),
          "strip boundaries and the original viewport preserve annotation pixels");
}
static void checkOcrDialog(const QString &program)
{
    QImage sample(930, 140, QImage::Format_RGB32);
    sample.fill(Qt::white);
    {
        QPainter painter(&sample);
        QFont font("Microsoft YaHei");
        font.setPixelSize(46);
        painter.setFont(font);
        painter.drawText(14, 88, "截图文字识别  Offline OCR 12345");
    }
    for (bool dark : {false, true})
    {
        PanelStyle::setTheme(dark);
        ScreenshotOcrDialog dialog(sample);
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &dialog, [&] {
            auto *result = dialog.findChild<QPlainTextEdit *>("ocrResult");
            if (result->toPlainText().isEmpty())
                return;
            const auto text = result->toPlainText();
            check(text.contains("截图文字识别") && text.contains("Offline OCR 12345"), "offline bilingual OCR");
            auto *copy = button(&dialog, "复制全部");
            auto *back = button(&dialog, "返回截图");
            check(dialog.focusWidget() == back, "OCR keeps keyboard focus on its initial control");
            QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
            QApplication::sendEvent(back, &tab);
            check(dialog.focusWidget() == copy, "Tab moves from Back to Copy");
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(copy, &press);
            QApplication::sendEvent(copy, &release);
            check(QGuiApplication::clipboard()->text() == text, "Space on Copy copies OCR text");
            check(dialog.isVisible(), "Copy leaves text visible");
            QApplication::sendEvent(copy, &tab);
            check(dialog.focusWidget() == result, "Tab moves from Copy into the selectable result");
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(result, &escape);
            check(!dialog.isVisible(), "Escape closes OCR");
        });
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &dialog, [&] {
            auto *status = dialog.findChild<QLabel *>("ocrStatus");
            fprintf(stderr, "OCR status: %s\n", qPrintable(status->text()));
            check(false, "OCR result did not arrive");
        });
        poll.start(40);
        timeout.start(10000);
        dialog.recognize(program);
        dialog.exec();
    }
    PanelStyle::setTheme(false);
    fprintf(stderr, "Offline simplified Chinese and English OCR, both themes and keyboard passed.\n");
}
static void checkRecordingControlsWithoutExclusion()
{
    const auto desktop = freezeDesktop();
    RecordHud hud([](WId) { return false; });
    bool started = false, stopped = false;
    int pauseClicks = 0;
    hud.togglePause = [&] { ++pauseClicks; };
    hud.stopRequested = [&] { stopped = true; };
    hud.prepare(desktop.bounds, false, false, [&](RecordingOptions) { started = true; }, [] {}, {}, true);
    button(&hud, "开始录制")->click();
    auto *card = hud.findChild<QWidget *>("recordingCountdown");
    auto *number = hud.findChild<QLabel *>("recordingCountdownNumber");
    check(card && card->isVisible() && number && number->text() == "3" && button(card, "取消")->isEnabled(),
          "the countdown shows a distinct card with a large number and an enabled cancel action");
    wait(1100);
    check(number->isVisible() && number->text() == "2", "the countdown card updates the remaining seconds");
    wait(2200);
    check(started && hud.isVisible(), "the recording bar stays visible when Windows rejects capture exclusion");
    check(!card->isVisible(), "the countdown card disappears once recording begins");
    const auto windows = QApplication::topLevelWidgets();
    const auto edges = std::count_if(windows.cbegin(), windows.cend(), [](QWidget *window) {
        return window->objectName() == "recordingEdge" && window->isVisible();
    });
    check(edges == 4 * desktop.monitors.size(), "full-screen outlines stay visible when capture exclusion is rejected");
    hud.updateRecording(true, false, true, {});
    button(&hud, "暂停")->click();
    hud.updateRecording(false, true, true, {});
    button(&hud, "继续")->click();
    button(&hud, "停止保存")->click();
    check(pauseClicks == 2 && stopped, "pause, resume and stop still work without capture exclusion");
    hud.finish();

    bool cancelled = false;
    hud.prepare(desktop.bounds, false, false, [](RecordingOptions) {}, [&] { cancelled = true; }, {}, true);
    button(&hud, "开始录制")->click();
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&hud, &escape);
    check(cancelled && !hud.isVisible(), "Escape cancels the countdown card and closes the preparation UI");
}

int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setStyle("Fusion");
    PanelStyle::setTheme(false);
    const auto args = app.arguments();
    if (args.value(1) == "--recording-controls")
    {
        checkRecordingControlsWithoutExclusion();
        return 0;
    }
    if (args.value(1) == "--ocr-program")
        checkOcrDialog(args.value(2));
    checkRecordingControlsWithoutExclusion();
    checkDocumentStitching();
    QTemporaryDir temp;
    check(temp.isValid(), "temp dir");
    Paper paper;
    paper.resize(420, 320);
    paper.move(QGuiApplication::primaryScreen()->availableGeometry().topLeft() + QPoint(65, 85));
    paper.show();
    paper.raise();
    wait(320);
    DwmFlush();
    auto frame = freezeDesktop();
    const auto tile = *std::find_if(frame.monitors.cbegin(), frame.monitors.cend(),
                                    [&](auto t) { return t.screen == paper.screen(); });
    const QPoint origin = paper.mapToGlobal(QPoint());
    QPoint a = origin + QPoint(20, 20), b = origin + QPoint(350, 265);
    const QRect lg = tile.screen->geometry();
    auto physical = [&](QPoint pos) {
        return tile.physical.topLeft() +
               QPoint(qFloor((pos.x() - lg.x()) * double(tile.physical.width()) / lg.width()),
                      qFloor((pos.y() - lg.y()) * double(tile.physical.height()) / lg.height()));
    };
    QRect region(physical(a), physical(b));
    paper.baseHeight = region.height();
    POINT client{};
    ClientToScreen(reinterpret_cast<HWND>(paper.winId()), &client);
    QPoint docStart = region.topLeft() - QPoint(client.x, client.y);
    const QPoint originalMouse = QCursor::pos();
    auto restoreMouse = qScopeGuard([&] { QCursor::setPos(originalMouse); });
    checkWindowSelection(paper, temp.path());
    fprintf(stderr, "Window selection and long shot preview checks passed.\n");
    QCursor::setPos(a);
    wait(80);
    auto selectionCursor = [&](bool recording) {
        QCursor observed;
        QTimer::singleShot(100, [&] {
            auto *overlay = QApplication::widgetAt(a);
            check(overlay && overlay->window()->objectName() == "captureOverlay", "selector under stationary pointer");
            observed = overlay->cursor();
            CURSORINFO native{sizeof(native)};
            check(GetCursorInfo(&native) && (native.flags & CURSOR_SHOWING) &&
                      native.hCursor != LoadCursorW(nullptr, IDC_ARROW) && native.hCursor != LoadCursorW(nullptr, IDC_CROSS),
                  "Windows shows mode cursor with stationary pointer");
            QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(overlay, &cancel);
        });
        if (recording)
            pickRegion(frame);
        else
            captureScreenshot(frame, temp.path());
        wait(60);
        CURSORINFO restored{sizeof(restored)};
        check(GetCursorInfo(&restored) && restored.hCursor == LoadCursorW(nullptr, IDC_ARROW),
              "leaving selection restores the underlying window cursor");
        return observed.pixmap().toImage();
    };
    const auto shotCursor = selectionCursor(false);
    const auto recordCursor = selectionCursor(true);
    check(!shotCursor.isNull() && !recordCursor.isNull() && shotCursor != recordCursor,
          "screenshot and recording show distinct mode cursors before the first mouse move");
    {
        RecordHud hud;
        const QPoint center = (a + b) / 2, moveBy(20, 12), growBy(22, 18);
        auto expected = region.translated(physical(center + moveBy) - physical(center));
        expected.setBottomRight(physical(b + moveBy + growBy));
        QTimer::singleShot(100, [&] {
            auto *under = QApplication::widgetAt(a);
            check(under && under->window()->objectName() == "captureOverlay",
                  "recording starts with a desktop selection overlay");
            auto *view = under->window();
            auto drag = [&](QPoint from, QPoint to) {
                mouse(view, QEvent::MouseButtonPress, from);
                mouse(view, QEvent::MouseMove, to);
                mouse(view, QEvent::MouseButtonRelease, to);
            };
            drag(a, b);
            check(view->isVisible() && hud.preparing(), "recording keeps the mask while awaiting confirmation");
            drag(center, center + moveBy);
            drag(b + moveBy, b + moveBy + growBy);
            button(&hud, "开始录制")->click();
            check(!surface("captureOverlay"), "recording dismisses the mask before its countdown");
        });
        const auto prepared = prepareRecordingRegion(frame, hud, false, false, "original");
        check(prepared && prepared->area == expected && !surface("captureOverlay"),
              "the final recording region uses the moved and resized rectangle with the mask gone");
        hud.finish();
    }
    {
        PanelStyle::setTheme(true);
        RecordHud hud;
        bool started = false;
        hud.prepare(region, false, false, [&](RecordingOptions settings) {
            started = !settings.startAt.isValid() && settings.durationMs == 0;
        }, [] {});
        wait(80);
        const auto firstSize = hud.size();
        auto *firstDurationMode = hud.findChild<QFrame *>("recordingDurationMode");
        check(firstDurationMode != nullptr, "recording duration controls are visible on first opening");
        const auto firstModes = firstDurationMode->findChildren<QRadioButton *>();
        check(firstModes.size() == 2, "recording duration offers two choices");
        firstModes.last()->click();
        check(hud.width() == firstSize.width(), "opening the minute entry keeps the initial toolbar width");
        firstModes.first()->click();
        check(hud.size() == firstSize, "collapsing minutes restores the initial toolbar size");
        auto visibleInDesktopCapture = [](QWidget *widget) {
            DWORD affinity = WDA_NONE;
            return !GetWindowDisplayAffinity(reinterpret_cast<HWND>(widget->winId()), &affinity) || affinity == WDA_NONE;
        };
        check(visibleInDesktopCapture(&hud), "recording preparation remains visible in desktop capture");
        RECT toolbar{};
        check(GetWindowRect(reinterpret_cast<HWND>(hud.winId()), &toolbar) &&
                  !region.intersects(QRect(toolbar.left, toolbar.top, toolbar.right - toolbar.left,
                                          toolbar.bottom - toolbar.top)),
              "the recording controls dock clear of the selected area");
        int recordingEdges = 0;
        for (auto *edge : QApplication::topLevelWidgets())
            if (edge->objectName() == "recordingEdge" && edge->isVisible())
            {
                RECT line{};
                check(GetWindowRect(reinterpret_cast<HWND>(edge->winId()), &line) &&
                          !region.intersects(QRect(line.left, line.top, line.right - line.left, line.bottom - line.top)),
                      "recording border stays outside the capture pixels");
                check(visibleInDesktopCapture(edge), "recording border remains visible in desktop capture");
                ++recordingEdges;
            }
        check(recordingEdges == 4, "confirmed recording region remains outlined");
        auto *badge = surface("recordPointerBadge");
        check(badge && badge->windowFlags().testFlag(Qt::WindowTransparentForInput), "recording pointer in preparation");
        check(visibleInDesktopCapture(badge), "preparation cursor indicator remains visible in desktop capture");
        QCursor::setPos(a);
        wait(80);
        auto startPos = badge->pos();
        QCursor::setPos(b);
        wait(80);
        check(badge->pos() != startPos && (badge->pos() - b).manhattanLength() < 60, "badge follows pointer");
        button(&hud, "开始录制")->click();
        check(visibleInDesktopCapture(&hud) && visibleInDesktopCapture(badge),
              "recording countdown remains visible in desktop capture");
        wait(3200);
        check(started && !hud.preparing(), "countdown starts recording and exits preparation");
        hud.updateRecording(true, false, true, {});
        check(hud.isVisible() && visibleInDesktopCapture(&hud), "recording controls outside the capture remain visible");
        DWORD affinity = 0;
        if (GetWindowDisplayAffinity(reinterpret_cast<HWND>(badge->winId()), &affinity) && affinity == 0x11)
        {
            check(badge->isVisible(), "recording pointer is visible and excluded from capture");
            fprintf(stderr, "recording pointer visible with capture exclusion\n");
            hud.updateRecording(false, true, true, {});
            check(badge->isVisible() && !static_cast<QLabel *>(badge)->text().isEmpty(), "pause indicator");
        }
        else
        {
            check(!badge->isVisible(), "unsupported exclusion hides badge during recording");
            fprintf(stderr, "recording pointer using capture-exclusion fallback\n");
        }
        hud.finish();
        check(!badge->isVisible(), "stop removes recording pointer");
        QCursor::setPos(a);
        hud.prepare(frame.bounds, false, false, [](RecordingOptions) {}, [] {}, {}, true);
        check(badge->isVisible() && visibleInDesktopCapture(badge) && visibleInDesktopCapture(&hud),
              "starting another preparation restores visibility to the controls and pointer");
        const auto point = physical(a);
        MONITORINFO monitor{sizeof(monitor)};
        check(GetMonitorInfoW(MonitorFromPoint(POINT{point.x(), point.y()}, MONITOR_DEFAULTTONULL), &monitor),
              "the monitor under the cursor is available");
        const auto docked = windowBounds(hud);
        check(qAbs(docked.center().x() - (monitor.rcWork.left + monitor.rcWork.right - 1) / 2) <= 1 &&
                  docked.bottom() == monitor.rcWork.bottom - 13,
              "full-screen controls are centered along the bottom of the launch monitor's work area");
        recordingEdges = 0;
        for (auto *edge : QApplication::topLevelWidgets())
            if (edge->objectName() == "recordingEdge" && edge->isVisible())
            {
                check(frame.bounds.contains(windowBounds(*edge)), "full-screen borders are drawn on the desktop");
                ++recordingEdges;
            }
        check(recordingEdges == frame.monitors.size() * 4, "each full-screen monitor is outlined");
        hud.cancelPreparation();
        check(!badge->isVisible(), "cancel removes recording pointer");
        hud.beginScheduled(frame.bounds, {}, true);
        recordingEdges = 0;
        for (auto *edge : QApplication::topLevelWidgets())
            if (edge->objectName() == "recordingEdge" && edge->isVisible())
            {
                ++recordingEdges;
                DWORD edgeAffinity = 0;
                if (GetWindowDisplayAffinity(reinterpret_cast<HWND>(edge->winId()), &edgeAffinity))
                    check(edgeAffinity == 0x11 || edgeAffinity == WDA_NONE,
                          "recording borders use capture exclusion or remain visible as ordinary windows");
            }
        check(hud.isVisible() && recordingEdges == frame.monitors.size() * 4,
              "full-screen controls and outlines remain visible during recording");
        const auto active = windowBounds(hud);
        const bool anchored = qAbs(active.center().x() - docked.center().x()) <= 1 &&
                              active.bottom() == docked.bottom();
        if (!anchored)
            fprintf(stderr, "Full-screen HUD anchor before (%d,%d), during (%d,%d)\n", docked.center().x(),
                    docked.bottom(), active.center().x(), active.bottom());
        check(anchored, "full-screen controls remain anchored when recording starts");
        check(!surface("captureOverlay"), "full-screen recording does not use a selection mask");
        hud.finish();
        PanelStyle::setTheme(false);
        RecordingOptions confirmed;
        hud.prepare(region, true, false, [&](RecordingOptions settings) { confirmed = settings; }, [] {});
        for (auto *source : {button(&hud, "系统声音"), button(&hud, "麦克风")})
        {
            const auto before = source->grab().toImage();
            source->click();
            const auto after = source->grab().toImage();
            const QRect topEdges(0, 0, before.width(), qRound(5 * before.devicePixelRatio()));
            check(before != after && before.copy(topEdges) == after.copy(topEdges),
                  "audio selection changes the label or icon without adding a background or border");
            source->click();
        }
        auto *startMode = hud.findChild<QFrame *>("recordingStartMode");
        auto *durationMode = hud.findChild<QFrame *>("recordingDurationMode");
        check(startMode && durationMode, "preparation offers visible start and duration choices");
        const auto starts = startMode->findChildren<QRadioButton *>();
        const auto choices = durationMode->findChildren<QRadioButton *>();
        auto *date = hud.findChild<QDateTimeEdit *>();
        auto *duration = hud.findChild<QSpinBox *>();
        check(starts.size() == 2 && choices.size() == 2 && date && duration,
              "preparation offers start and duration settings");
        auto *immediate = starts[0], *scheduled = starts[1];
        auto *unlimited = choices[0], *limited = choices[1];
        check(immediate->isChecked() && unlimited->isChecked() && !date->isVisible() && !duration->isVisible(),
              "default timing choices keep both editors collapsed");
        const int compactHeight = hud.height();
        const int bottom = durationMode->mapTo(&hud, QPoint(0, durationMode->height())).y();
        check(compactHeight - bottom <= 16, "collapsed timing controls leave no empty editor row");
        QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        immediate->setFocus();
        QApplication::sendEvent(immediate, &right);
        check(scheduled->isChecked() && date->isVisible() && !duration->isVisible(),
              "the right arrow selects a scheduled start and only reveals the date editor");
        immediate->click();
        check(!date->isVisible() && hud.height() == compactHeight, "immediate start collapses the date editor");
        unlimited->setFocus();
        QApplication::sendEvent(unlimited, &right);
        check(limited->isChecked() && duration->isVisible() && hud.height() > compactHeight,
              "the right arrow selects a limit and expands its minute field");
        duration->setValue(3);
        unlimited->click();
        check(!duration->isVisible() && hud.height() == compactHeight, "switching back restores the compact height");
        limited->click();
        check(duration->isVisible() && duration->value() == 3, "the minute entry survives switching modes");
        scheduled->click();
        check(date->isVisible() && duration->isVisible(), "scheduled start and a time limit reveal their editors");
        date->setDateTime(QDateTime::currentDateTime().addSecs(-300));
        button(&hud, "确认计划")->click();
        check(hud.preparing() && hud.findChild<QLabel *>("recordingTimeError")->isVisible(),
              "a past start stays in preparation and explains the field error");
        date->setDateTime(QDateTime::currentDateTime().addSecs(120));
        button(&hud, "确认计划")->click();
        check(confirmed.startAt > QDateTime::currentDateTime() && confirmed.durationMs == 180000 && confirmed.speaker &&
                  !hud.preparing() && !hud.isVisible() && !badge->isVisible(),
              "confirming a future plan stores the settings and removes preparation overlays");
        hud.beginScheduled(region, confirmed);
        check(hud.isVisible() && !hud.preparing(), "scheduled recording enters the recording controls directly");
        hud.finish();
    }
    auto select = [&](bool nativeDrag) {
        auto *w = surface("captureOverlay");
        for (auto *top : QApplication::topLevelWidgets())
            if (top->isVisible() && top->objectName() == "captureOverlay" && top->screen() == paper.screen())
                w = top;
        check(w != nullptr, "selector");
        if (nativeDrag)
        {
            // Queue the entire drag before Qt dispatches the press. Each event
            // must retain its original position even though the cursor has moved.
            const auto first = physical(a), last = physical(b);
            SetCursorPos(first.x(), first.y());
            INPUT input{};
            input.type = INPUT_MOUSE;
            input.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            check(SendInput(1, &input, sizeof(input)) == 1, "native press");
            SetCursorPos(last.x(), last.y());
            input.mi.dwFlags = MOUSEEVENTF_LEFTUP;
            check(SendInput(1, &input, sizeof(input)) == 1, "native release");
        }
        else
        {
            mouse(w, QEvent::MouseButtonPress, a);
            mouse(w, QEvent::MouseMove, b);
            mouse(w, QEvent::MouseButtonRelease, b);
        }
        return w;
    };
    QTimer::singleShot(120, [&] {
        auto *overlay = select(false);
        check(!overlay->findChild<QToolButton *>("captureExtractText"), "OCR button is absent without the plugin");
        button(overlay, "取消 (Esc)")->click();
    });
    captureScreenshot(frame, temp.path());
    auto checkResultOwner = [&](QImage image, QWidget &owner) {
        ScreenshotOcrDialog dialog(std::move(image), &owner);
        dialog.showError("请返回截图后重试。");
        QTimer::singleShot(60, &dialog, [&] {
            check(owner.isVisible() && QApplication::activeModalWidget() == &dialog, "OCR opens over the live capture");
            const auto center = windowBounds(dialog).center();
            const auto foreground = GetAncestor(WindowFromPoint(POINT{center.x(), center.y()}), GA_ROOT);
            check(foreground == reinterpret_cast<HWND>(dialog.winId()), "OCR is in front of the screenshot overlay");
            button(&dialog, "返回截图")->click();
        });
        dialog.exec();
        check(owner.isVisible(), "closing OCR leaves its capture open");
    };
    for (const bool fullScreen : {false, true})
    {
        PanelStyle::setTheme(fullScreen);
        QImage received;
        const QString saved = temp.filePath("after-ocr.png");
        QTimer::singleShot(120, [&] {
            auto *overlay = fullScreen ? surface("captureOverlay") : select(false);
            check(overlay != nullptr, "capture overlay for OCR");
            if (fullScreen)
                for (auto *top : QApplication::topLevelWidgets())
                    if (top->isVisible() && top->findChild<QToolButton *>("captureExtractText"))
                        overlay = top;
            if (!fullScreen)
            {
                button(overlay, "矩形")->click();
                mouse(overlay, QEvent::MouseButtonPress, a + QPoint(42, 44));
                mouse(overlay, QEvent::MouseMove, a + QPoint(140, 116));
                mouse(overlay, QEvent::MouseButtonRelease, a + QPoint(140, 116));
                check(button(overlay, "撤销 (Ctrl+Z)")->isEnabled(), "annotation is ready before OCR");
            }
            auto *ocr = button(overlay, "提取文字");
            ocr->setFocus();
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(ocr, &press);
            QApplication::sendEvent(ocr, &release);
            check(overlay->isVisible() && overlay->focusWidget() == ocr, "screenshot focus is restored after OCR");
            if (fullScreen)
                button(overlay, "复制并完成 (Enter)")->click();
            else
            {
                saveDialog(saved);
                button(overlay, "保存 PNG (Ctrl+S)")->click();
            }
        });
        captureScreenshot(frame, temp.path(), fullScreen, false, [&](QImage image, QWidget &owner) {
            received = image;
            checkResultOwner(std::move(image), owner);
        });
        const auto expected = fullScreen ? frame.image : frame.image.copy(region.translated(-frame.bounds.topLeft()));
        const auto exported = fullScreen ? QGuiApplication::clipboard()->image() : QImage(saved);
        check(received.size() == expected.size() && samePixels(exported, received),
              "OCR and the subsequent screenshot output contain identical pixels");
        check(samePixels(received, expected) == fullScreen, "annotations survive OCR and screenshot output");
    }
    PanelStyle::setTheme(false);
    QImage longOcr;
    const auto originalOffset = paper.offset;
    QTimer::singleShot(120, [&] { select(false); });
    QTimer::singleShot(420, [&] {
        auto *bar = surface("滚动长截图");
        check(bar != nullptr, "long shot preview for OCR");
        button(bar, "查看全图")->click();
        button(bar, "提取文字")->click();
        check(bar->isVisible() && button(bar, "跟随拼接")->isChecked(), "OCR leaves the long shot preview mode intact");
        paper.offset += 60;
        paper.update();
        QTimer::singleShot(400, bar, [&, bar] {
            const auto dimensions = QString("%1 × %2 px").arg(region.width()).arg(region.height() + 60);
            const auto labels = bar->findChildren<QLabel *>();
            check(std::any_of(labels.cbegin(), labels.cend(), [&](auto *label) { return label->text() == dimensions; }),
                  "long shot keeps stitching after OCR closes");
            button(bar, "复制长图")->click();
        });
    });
    captureScreenshot(frame, temp.path(), false, true, [&](QImage image, QWidget &owner) {
        longOcr = image;
        checkResultOwner(std::move(image), owner);
    });
    check(longOcr.size() == region.size() && QGuiApplication::clipboard()->image().height() == region.height() + 60,
          "OCR reads the current long shot and the continued stitch can still be copied");
    paper.offset = originalOffset;
    paper.update();
    fprintf(stderr, "Region, full screen and scrolling capture remain usable after OCR.\n");
    auto run = [&](bool longImage, bool direct = false, bool reverse = false) {
        paper.raise();
        paper.activateWindow();
        wait(120);
        DwmFlush();
        frame = freezeDesktop();
        fprintf(stderr, "test: %s\n", direct ? "long shortcut" : longImage ? "long toolbar" : "brush");
        QImage initialPreview;
        auto path = temp.filePath(longImage ? "long.png" : "mosaic.png");
        QTimer::singleShot(180, [&] {
            auto *w = select(direct);
            if (longImage)
            {
                QTimer::singleShot(260, [&] {
                    auto *bar = surface("滚动长截图");
                    check(bar != nullptr, "long shot controls");
                    check(!bar->findChild<QPushButton *>("longShotExtractText"), "long shot hides OCR without the plugin");
                    int edgeCount = 0, shadeCount = 0;
                    for (auto *layer : QApplication::topLevelWidgets())
                        if (layer->isVisible() &&
                            (layer->objectName() == "longShotEdge" || layer->objectName() == "longShotShade"))
                        {
                            RECT r{};
                            check(GetWindowRect(reinterpret_cast<HWND>(layer->winId()), &r) &&
                                      !region.intersects(QRect(r.left, r.top, r.right - r.left, r.bottom - r.top)) &&
                                      layer->windowFlags().testFlag(Qt::WindowTransparentForInput),
                                  "outline and shade stay outside capture pixels and pass through input");
                            if (layer->objectName() == "longShotEdge")
                                ++edgeCount;
                            else
                                ++shadeCount;
                        }
                    check(edgeCount == 4 && shadeCount >= 4, "selection stays outlined and shaded while scrolling");
                    const auto shaded = freezeDesktop();
                    const QPoint outside = region.topLeft() - QPoint(13, 13) - frame.bounds.topLeft();
                    int dimming = 0;
                    for (int y = 0; y < 8; ++y)
                    {
                        const auto point = outside + QPoint(0, y);
                        dimming = qMax(dimming, frame.image.pixelColor(point).lightness() -
                                               shaded.image.pixelColor(point).lightness());
                    }
                    check(dimming > 30, "the mask dims the live desktop outside the selection");
                    auto *preview = bar->findChild<QAbstractScrollArea *>("longPreview");
                    check(preview && preview->isVisible(), "initial live preview");
                    initialPreview = preview->viewport()->grab().toImage();
                    paper.sincePaint.invalidate();
                    preview->viewport()->installEventFilter(&paper);
                    if (reverse)
                    {
                        auto *direction = bar->findChild<QComboBox *>();
                        check(direction && direction->accessibleName() == "自动滚动方向", "auto scroll direction");
                        direction->setCurrentIndex(1);
                    }
                    button(bar, "自动滚动")->click();
                });
                if (reverse)
                    QTimer::singleShot(1450, [&] {
                        auto *bar = surface("滚动长截图");
                        auto *preview = bar ? bar->findChild<QAbstractScrollArea *>("longPreview") : nullptr;
                        check(preview && paper.offset == 0, "auto scroll upwards");
                        check(preview->verticalScrollBar()->maximum() > 0 && preview->verticalScrollBar()->value() == 0,
                              "upwards preview follows top");
                        button(bar, "停止滚动")->click();
                        const auto hwnd = reinterpret_cast<HWND>(paper.winId());
                        // Reverse manually, crossing the starting viewport and extending the other end.
                        for (int i = 0; i < 5; ++i)
                            QTimer::singleShot(i * 150, [&paper, hwnd] {
                                POINT pt{60,60};
                                ClientToScreen(hwnd, &pt);
                                PostMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), MAKELPARAM(pt.x,pt.y));
                            });
                    });
                QTimer::singleShot(3150, [&] {
                    auto *bar = surface("滚动长截图");
                    if (bar && paper.offset != paper.maxOffset)
                    {
                        for (auto *l : bar->findChildren<QLabel *>())
                            fprintf(stderr, "%s\n", l->text().toUtf8().constData());
                        fprintf(stderr, "scroll offset %d\n", paper.offset);
                    }
                    check(bar && paper.offset == paper.maxOffset, "scrolling reached target");
                    auto *preview = bar->findChild<QAbstractScrollArea *>("longPreview");
                    auto *scroll = preview->verticalScrollBar();
                    check(scroll->maximum() > 0 && scroll->value() == scroll->maximum(), "preview follows new rows");
                    check(preview->viewport()->grab().toImage() != initialPreview, "preview changed as pages joined");
                    button(bar, "查看全图")->click();
                    check(scroll->maximum() == 0, "whole image fits in preview");
                    button(bar, "跟随拼接")->click();
                    check(scroll->maximum() > 0 && scroll->value() == scroll->maximum(), "resumed following");
                    saveDialog(path);
                    button(bar, "保存 PNG")->click();
                });
                if (!direct)
                    button(w, "滚动长截图")->click();
            }
            else
            {
                button(w, "马赛克")->click();
                mouse(w, QEvent::MouseButtonPress, a + QPoint(34, 38));
                mouse(w, QEvent::MouseMove, a + QPoint(190, 38));
                mouse(w, QEvent::MouseButtonRelease, a + QPoint(190, 170));
                saveDialog(path);
                button(w, "保存 PNG (Ctrl+S)")->click();
            }
        });
        captureScreenshot(frame, temp.path(), false, direct);
        QImage out(path);
        check(!out.isNull(), "PNG written");
        int added = longImage ? paper.maxOffset : 0;
        check(out.size() == region.size() + QSize(0, added), "export dimensions");
        if (longImage)
        {
            // Every pixel across all three joins, including the final viewport, must match the source.
            for (int y = 0; y < out.height(); ++y)
                for (int x = 0; x < out.width(); ++x)
                    check(out.pixelColor(x, y).rgb() == paper.doc.pixelColor(docStart + QPoint(x, y)).rgb(),
                          "scroll seam or source content");
        }
        else
        {
            auto original = frame.image.copy(region.translated(-frame.bounds.topLeft()));
            auto at = [&](int x, int y) { return physical(a + QPoint(x, y)) - region.topLeft(); };
            for (QPoint blank : {at(95, 97), at(80, 78), at(20, 178)})
                check(out.pixelColor(blank) == original.pixelColor(blank), "outside brush changed");
            for (QPoint ink : {at(100, 38), at(190, 140)})
                check(out.pixelColor(ink) != original.pixelColor(ink), "missing brush segment");
        }
    };
    QTimer::singleShot(18000, [] { check(false, "capture UI timeout"); });
    run(false);
    run(true);
    paper.offset = 0;
    paper.raise();
    paper.repaint();
    wait(150);
    DwmFlush();
    QFile::remove(temp.filePath("long.png"));
    run(true, true);
    fprintf(stderr, "preview repaint delays (ms):");
    for (auto ms : paper.previewDelays)
        fprintf(stderr, " %lld", ms);
    fprintf(stderr, "\n");
    paper.offset = 120;
    paper.maxOffset = 300;
    paper.repaint();
    wait(150);
    QFile::remove(temp.filePath("long.png"));
    run(true, true, true);
    puts("Freehand mosaic and real scrolling PNG pixel checks passed.");
}
