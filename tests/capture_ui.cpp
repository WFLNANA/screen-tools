#include "capture/capture.h"
#include "capture/recordingregion.h"
#include "capture/timedscreenshot.h"
#include "ui/panelstyle.h"
#include "recording/recordhud.h"
#include "capture/screenshotocr.h"
#include "capture/scrollstitch.h"
#include <QColorSpace>
#include <QSaveFile>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <dwmapi.h>
#include <stdexcept>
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
    const auto pointerBefore = QCursor::pos();
    QTimer::singleShot(125, enter);
    const auto picked = pickRegion(frame);
    if (picked != lowerBounds)
        qWarning() << "Window selection: expected" << lowerBounds << "foreground" << frame.foregroundWindow
                   << "picked" << picked.value_or(QRect()) << "upper" << upperBounds
                   << "cursor" << pointerBefore << QCursor::pos() << "style"
                   << Qt::hex << GetWindowLongPtrW(lowerHandle, GWL_EXSTYLE);
    check(picked == lowerBounds, "stationary cursor keeps the foreground window selected for recording");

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
static void checkOcrDialog()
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
        dialog.exec();
    }
    PanelStyle::setTheme(false);
    fprintf(stderr, "Offline simplified Chinese and English OCR, both themes and keyboard passed.\n");
}
static void checkDesktopDisplaySelection()
{
    const QList<DesktopDisplay> displays{
        {"left", {-1920, 0, 1920, 1080}},
        {"main", {0, 0, 1920, 1080}, true},
        {"right", {1920, -240, 1280, 1024}}
    };
    const auto single = defaultCaptureDisplays(displays, QPoint(-300, 300), false);
    check(single.size() == 1 && single.first().device == "left", "single-screen capture follows the cursor");
    check(defaultCaptureDisplays(displays, std::nullopt, false).first().primary,
          "single-screen capture falls back to the primary display");
    const auto dual = defaultCaptureDisplays(displays.mid(0, 2), QPoint(-300, 300), true);
    check(dual.size() == 2 && dual[0].device == "left" && dual[1].device == "main",
          "two displays are both selected in multi-screen mode");
    const auto initial = defaultCaptureDisplays(displays, QPoint(2200, -50), true);
    check(initial.size() == 1 && initial.first().device == "right",
          "the multi-screen picker starts on the monitor under the cursor");
    for (bool dark : {false, true})
    {
        PanelStyle::setTheme(dark);
        const QString title = dark ? QStringLiteral("选择截图的显示器") : QStringLiteral("选择录制的显示器");
        QTimer::singleShot(0, [&] {
            auto *dialog = QApplication::activeModalWidget();
            check(dialog && dialog->windowTitle() == title, "the multi-screen picker is modal and names the action");
            auto *list = dialog->findChild<QListWidget *>();
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            check(list && list->count() == 3 && buttons, "all three screens are offered");
            auto *confirm = buttons->button(QDialogButtonBox::Ok);
            check(list->item(2)->checkState() == Qt::Checked && confirm->isEnabled(),
                  "the picker reflects the initial cursor monitor");
            QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(list, &space);
            check(!confirm->isEnabled(), "an empty screen selection cannot be confirmed");
            list->setCurrentRow(0);
            QApplication::sendEvent(list, &space);
            list->setCurrentRow(2);
            QApplication::sendEvent(list, &space);
            check(confirm->isEnabled(), "keyboard selection re-enables confirmation");
            confirm->click();
        });
        const auto selected = chooseCaptureDisplays(displays, initial, title, nullptr);
        check(selected.size() == 2 && selected[0].device == "left" && selected[1].device == "right",
              "the picker returns the checked monitors only");
        const auto bounds = displayBounds(selected);
        const auto area = bounds[0].united(bounds[1]);
        QRegion masks;
        for (const auto &mask : displayMasks(area, bounds))
            masks += mask;
        check(masks.contains(QPoint(2400, 400)), "an unselected screen inside the bounding box is masked");
        check(!masks.contains(QPoint(100, 400)) && !masks.contains(QPoint(4000, 100)),
              "selected displays stay visible at negative desktop coordinates and mixed heights");
        check(displayMasks(bounds.first(), {bounds.first()}).isEmpty(),
              "a single display needs no mask");
        auto changed = displays;
        changed[2].bounds.translate(0, 100);
        check(selectedDisplaysAvailable(selected, displays) &&
              !selectedDisplaysAvailable(selected, changed),
              "scheduled recording checks that the selected displays retain their positions");
    }
    PanelStyle::setTheme(false);
    QTimer::singleShot(0, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog != nullptr, "the screen picker opens before cancelling");
        dialog->reject();
    });
    check(chooseCaptureDisplays(displays, initial, "选择截图的显示器", nullptr).isEmpty(),
          "cancelling returns no screens");
    puts("Full-screen display selection, keyboard controls and mask geometry passed.");
}

static void checkScopedScreenshot()
{
    const auto display = desktopDisplayFor(*QGuiApplication::primaryScreen());
    check(display.has_value(), "physical screenshot display is available");
    const auto frame = freezeDesktop({*display});
    check(frame.bounds == display->bounds && frame.image.size() == display->bounds.size() &&
              frame.image.format() == QImage::Format_RGB32 && frame.image.devicePixelRatio() == 1 &&
              frame.monitors.size() == 1 && frame.monitors.first().screen == QGuiApplication::primaryScreen(),
          "the full-screen screenshot freezes just the selected screen");
    auto disconnected = *display;
    disconnected.device += "-disconnected";
    bool rejected = false;
    try
    {
        freezeDesktop({disconnected});
    }
    catch (const std::runtime_error &)
    {
        rejected = true;
    }
    check(rejected, "a missing selected screen cannot fall back to a different screenshot");
    bool shared = false;
    QTimer::singleShot(120, [] {
        auto *overlay = surface("captureOverlay");
        check(overlay, "full-screen editor opens");
        button(overlay, "提取文字")->click();
        button(overlay, "取消 (Esc)")->click();
    });
    captureScreenshot(frame, {}, true, false, [&](QImage image, QWidget &) {
        shared = image.constBits() == frame.image.constBits();
    });
    check(shared, "unmarked full screen reuses frozen pixels");
    puts("Full-screen screenshot display filtering passed.");
}

static void checkTimedScreenshots()
{
    QTemporaryDir output;
    check(output.isValid(), "timed screenshot output directory");
    QWidget chart(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    chart.setAttribute(Qt::WA_StyledBackground);
    chart.resize(180, 120);
    chart.move(QGuiApplication::primaryScreen()->availableGeometry().center() - QPoint(90, 60));
    const QColor red("#c83228"), green("#28694d"), blue("#264bc0");
    auto paintChart = [&](QColor color) {
        chart.setStyleSheet("background: " + color.name());
        chart.repaint();
        DwmFlush();
    };
    chart.show();
    paintChart(red);
    wait(100);
    const auto region = windowBounds(chart).adjusted(12, 12, -12, -12);
    const auto display = desktopDisplayFor(*chart.screen());
    check(display.has_value() && display->bounds.contains(region), "the sample region lies on a real screen");
    QWidget owner;
    TimedScreenshot shots(owner);
    TimedScreenshotOptions options;
    options.intervalSeconds = 1;
    options.count = 2;
    QString batchPath, result;
    bool failed = false;
    QEventLoop finished;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &finished, &QEventLoop::quit);
    shots.completed = [&](const QString &message, const QString &path, bool warning) {
        result = message;
        batchPath = path;
        failed = warning;
        finished.quit();
    };
    auto waitForFinish = [&] {
        deadline.start(7000);
        finished.exec();
        deadline.stop();
        check(!shots.busy() && !failed, "timed screenshot completes without a timeout or error");
    };
    auto readImage = [&](const QString &name) { return QImage(QDir(batchPath).filePath(name)); };
    shots.changed = [&] {
        if (shots.status().contains("已保存 1 / 2"))
            paintChart(green);
    };
    shots.startBurst(region, {*display}, output.path(), options);
    wait(350);
    check(shots.busy() && QDir(output.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty(),
          "the first screenshot waits for the configured interval");
    waitForFinish();
    const auto first = readImage("0001.png"), second = readImage("0002.png");
    check(!batchPath.isEmpty() && QDir(batchPath).entryList({"*.png"}, QDir::Files).size() == 2 &&
              first.size() == region.size() && second.size() == region.size(),
          "exactly two PNGs are saved at the selected region size");
    check(first.pixelColor(first.rect().center()) == red && second.pixelColor(second.rect().center()) == green,
          "each frame is captured live at its own interval");

    shots.changed = [&] {
        if (shots.status().contains("已保存 1 / 2"))
            shots.cancel();
    };
    shots.startBurst(region, {*display}, output.path(), options);
    waitForFinish();
    wait(1100);
    check(result.contains("取消") && QDir(batchPath).entryList({"*.png"}, QDir::Files).size() == 1,
          "cancelling stops the next screenshot and preserves the saved PNG");
    shots.changed = {};

    bool elapsed = false;
    QImage delayed;
    const QList<MonitorTile> monitors{{chart.screen(), display->bounds}};
    shots.startDelay(region, monitors, 2, [&] {
        elapsed = true;
        check(!surface("timedScreenshotCountdown") && !surface("timedScreenshotOutline"),
              "the countdown and outline are removed before the desktop is grabbed");
        const auto frame = freezeDesktop({*display});
        QTimer::singleShot(120, [&] {
            auto *overlay = surface("captureOverlay");
            check(overlay, "the delayed screenshot opens the editor");
            button(overlay, "复制并完成 (Enter)")->click();
        });
        captureScreenshot(frame, output.path(), false, false, {}, region);
        delayed = QGuiApplication::clipboard()->image();
        finished.quit();
    });
    auto *badge = surface("timedScreenshotCountdown");
    auto *outline = surface("timedScreenshotOutline");
    check(badge && outline && outline->windowFlags().testFlag(Qt::WindowTransparentForInput) &&
              region.contains(windowBounds(*outline)), "the selected region keeps a click-through outline");
    auto *number = badge->findChild<QLabel *>("timedScreenshotSeconds");
    check(number && number->text() == "2 秒", "the countdown starts at the configured duration");
    wait(350);
    check(!elapsed, "the delayed capture does not grab the initial selection frame");
    paintChart(blue);
    wait(850);
    check(!elapsed && number->text() == "1 秒" && surface("timedScreenshotOutline"),
          "the countdown updates while the outline stays visible");
    deadline.start(7000);
    finished.exec();
    deadline.stop();
    check(elapsed && delayed.size() == region.size() && delayed.pixelColor(delayed.rect().center()) == blue,
          "the existing editor exports the preselected region captured after the delay");
    bool cancelledDelayRan = false;
    shots.startDelay(region, monitors, 1, [&] { cancelledDelayRan = true; });
    button(surface("timedScreenshotCountdown"), "取消延时截图")->click();
    wait(1100);
    check(!cancelledDelayRan && !shots.busy() && !surface("timedScreenshotOutline") &&
              !surface("timedScreenshotCountdown"), "cancelling removes the outline and prevents the screenshot");
    puts("Timed screenshots, interval saving, fixed delayed region and cancellation passed.");
}

static void checkTimedScreenshotToolbar()
{
    QTemporaryDir output;
    check(output.isValid(), "timed toolbar screenshot output directory");
    const auto display = desktopDisplayFor(*QGuiApplication::primaryScreen());
    check(display.has_value(), "the timed toolbar has a physical display");
    const auto frame = freezeDesktop({*display});
    const auto region = QRect(display->bounds.center() - QPoint(94, 50), QSize(188, 100));
    const TimedScreenshotOptions options{TimedScreenshotOptions::Delayed, 4, 7, 6};
    for (const auto mode : {TimedScreenshotOptions::Burst, TimedScreenshotOptions::Delayed})
    {
        QTimer::singleShot(120, [&] {
            auto *overlay = surface("captureOverlay");
            check(overlay, "the selected screenshot shows its toolbar");
            auto *timing = overlay->findChild<QWidget *>("captureTiming");
            check(timing && !timing->isVisible(), "timing choices are collapsed in the screenshot toolbar");
            auto *toggle = button(overlay, "定时截图");
            toggle->click();
            check(timing->isVisible() && !QApplication::activeModalWidget(),
                  "the timing controls expand inside the toolbar without a dialog");
            auto *burstMode = button(timing, "连续截图模式");
            auto *delayMode = button(timing, "延时截图模式");
            auto number = [&](const QString &name) -> QSpinBox * {
                for (auto *field : timing->findChildren<QSpinBox *>())
                    if (field->accessibleName() == name)
                        return field;
                return nullptr;
            };
            auto *interval = number("截图间隔"), *count = number("截图次数"), *seconds = number("延时时间");
            check(interval && count && seconds && interval->value() == 4 && count->value() == 7 &&
                      seconds->value() == 6 && seconds->isVisible() && !interval->isVisible() && !count->isVisible() &&
                      delayMode->isChecked() && overlay->focusWidget() == button(timing, "延时截图"),
                  "the initial toolbar only shows the preferred delayed mode");
            seconds->setValue(2);
            burstMode->click();
            check(!seconds->isVisible() && interval->isVisible() && count->isVisible(),
                  "continuous screenshots show only interval and count");
            if (mode == TimedScreenshotOptions::Delayed)
            {
                delayMode->click();
                check(seconds->isVisible() && !interval->isVisible() && !count->isVisible() && seconds->value() == 2,
                      "switching back restores the one-time delay");
            }
            button(timing, mode == TimedScreenshotOptions::Burst ? "连续截图" : "延时截图")->setFocus();
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(overlay->focusWidget(), &enter);
        });
        const auto selection = captureScreenshot(frame, output.path(), false, false, {}, region, options);
        check(selection && selection->area == region && selection->options.mode == mode &&
                  selection->options.intervalSeconds == 4 && selection->options.count == 7 &&
                  selection->options.delaySeconds == 2 && options.delaySeconds == 6,
              "the toolbar returns the region and its one-time timing options");
    }
    puts("Inline timed screenshot toolbar, saved defaults and keyboard activation passed.");
}

static void checkRecordingControlsWithoutExclusion()
{
    const auto desktop = freezeDesktop();
    QList<QRect> displays;
    for (const auto &monitor : desktop.monitors)
        displays.append(monitor.physical);
    RecordHud hud([](WId) { return false; });
    bool started = false, stopped = false;
    int pauseClicks = 0;
    hud.togglePause = [&] { ++pauseClicks; };
    hud.stopRequested = [&] { stopped = true; };
    hud.prepare(desktop.bounds, false, false, [&](RecordingOptions) { started = true; }, [] {}, {}, displays);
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

    const auto selected = displays.first().adjusted(20, 20, -20, -20);
    bool cancelled = false;
    hud.prepare(selected, false, false, [](RecordingOptions) {}, [&] { cancelled = true; }, {}, {selected});
    int selectedEdges = 0;
    for (auto *edge : QApplication::topLevelWidgets())
        if (edge->objectName() == "recordingEdge" && edge->isVisible())
        {
            check(selected.contains(windowBounds(*edge)), "outlines stay inside the selected display");
            ++selectedEdges;
        }
    check(selectedEdges == 4, "only the selected display is outlined");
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
    if (args.value(1) == "--recording-displays" || args.value(1) == "--capture-displays")
    {
        checkDesktopDisplaySelection();
        checkScopedScreenshot();
        return 0;
    }
    if (args.value(1) == "--recording-controls")
    {
        checkRecordingControlsWithoutExclusion();
        return 0;
    }
    if (args.value(1) == "--timed-screenshots")
    {
        checkTimedScreenshots();
        checkTimedScreenshotToolbar();
        return 0;
    }
    if (args.value(1) == "--ocr")
    {
        checkOcrDialog();
        return 0;
    }
    checkDesktopDisplaySelection();
    checkScopedScreenshot();
    checkTimedScreenshots();
    checkTimedScreenshotToolbar();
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
        QList<QRect> displays;
        for (const auto &monitor : frame.monitors)
            displays.append(monitor.physical);
        hud.prepare(frame.bounds, false, false, [](RecordingOptions) {}, [] {}, {}, displays);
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
        hud.beginScheduled(frame.bounds, {}, displays);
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
        check(button(overlay, "提取文字")->isEnabled(), "OCR is built into screenshots");
        button(overlay, "取消 (Esc)")->click();
    });
    captureScreenshot(frame, temp.path());
    int automaticOcr = 0;
    QTimer::singleShot(120, [&] {
        auto *overlay = select(false);
        check(automaticOcr == 1, "the text shortcut extracts on the first confirmed selection");
        button(overlay, "取消 (Esc)")->click();
    });
    captureScreenshot(frame, temp.path(), false, false, [&](QImage image, QWidget &owner) {
        check(owner.isVisible() && image.size() == region.size(), "text shortcut uses selected pixels");
        ++automaticOcr;
    }, {}, {}, CaptureStart::ExtractText);
    auto checkResultOwner = [&](QImage image, QWidget &owner) {
        ScreenshotOcrDialog dialog(std::move(image), &owner);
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
    const auto screenshotDisplay = desktopDisplayFor(*tile.screen);
    check(screenshotDisplay.has_value(), "the OCR test can select its display");
    const auto scopedFrame = freezeDesktop({*screenshotDisplay});
    for (const bool fullScreen : {false, true})
    {
        PanelStyle::setTheme(fullScreen);
        QImage received;
        const QString saved = temp.filePath("after-ocr.png");
        QTimer::singleShot(120, [&] {
            auto *overlay = fullScreen ? surface("captureOverlay") : select(false);
            check(overlay != nullptr, "capture overlay for OCR");
            if (fullScreen)
                check(windowBounds(*overlay) == screenshotDisplay->bounds, "full-screen overlay uses the selected display");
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
        captureScreenshot(fullScreen ? scopedFrame : frame, temp.path(), fullScreen, false, [&](QImage image, QWidget &owner) {
            received = image;
            checkResultOwner(std::move(image), owner);
        });
        const auto expected = fullScreen ? scopedFrame.image : frame.image.copy(region.translated(-frame.bounds.topLeft()));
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
        auto *view = bar->findChild<QTabBar *>();
        check(view && view->tabText(1) == "查看全图", "long shot view switch");
        view->setCurrentIndex(1);
        button(bar, "提取文字")->click();
        check(bar->isVisible() && view->currentIndex() == 1, "OCR leaves the long shot preview mode intact");
        paper.offset += 60;
        paper.update();
        QTimer::singleShot(0, bar, [&, bar] {
            const auto dimensions = QString("%1 × %2 px").arg(region.width()).arg(region.height() + 60);
            const auto labels = bar->findChildren<QLabel *>();
            const auto stitched = [&] {
                return std::any_of(labels.cbegin(), labels.cend(), [&](auto *label) { return label->text() == dimensions; });
            };
            // The capture worker resumes asynchronously after the modal OCR window closes.
            QElapsedTimer deadline;
            deadline.start();
            while (!stitched() && deadline.elapsed() < 2000)
                wait(30);
            check(stitched(), "long shot keeps stitching after OCR closes");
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
                    check(button(bar, "提取文字")->isEnabled(), "OCR is built into long shots");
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
                    auto *view = bar->findChild<QTabBar *>();
                    check(view && view->tabText(0) == "跟随滚动", "follow scroll mode");
                    view->setCurrentIndex(1);
                    check(scroll->maximum() == 0, "whole image fits in preview");
                    view->setCurrentIndex(0);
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
