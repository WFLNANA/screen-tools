#include "system/taskbarmetrics.h"
#include <QApplication>
#include <QEventLoop>
#include <QTimer>
#include <QScopeGuard>
#include <windows.h>
#include <cstdio>

static void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

// Include layered windows when measuring what the user actually sees.
static COLORREF screenPixel(POINT pt)
{
    HDC screen = GetDC(nullptr), copy = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, 1, 1);
    auto previous = SelectObject(copy, bitmap);
    BitBlt(copy, 0, 0, 1, 1, screen, pt.x, pt.y, SRCCOPY | CAPTUREBLT);
    const auto pixel = GetPixel(copy, 0, 0);
    SelectObject(copy, previous);
    DeleteObject(bitmap);
    DeleteDC(copy);
    ReleaseDC(nullptr, screen);
    return pixel;
}

static bool click(POINT pt, HWND expectedRoot)
{
    if (!expectedRoot || GetAncestor(WindowFromPoint(pt), GA_ROOT) != expectedRoot)
        return false;
    SetCursorPos(pt.x, pt.y);
    INPUT events[2]{};
    events[0].type = events[1].type = INPUT_MOUSE;
    events[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    events[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    return SendInput(2, events, sizeof(INPUT)) == 2;
}

static int fail(const char *message)
{
    fprintf(stderr, "%s\n", message);
    return 1;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    POINT originalCursor{};
    GetCursorPos(&originalCursor);
    HWND originalForeground = GetForegroundWindow();
    const auto restore = qScopeGuard([&] {
        SetCursorPos(originalCursor.x, originalCursor.y);
        if (IsWindow(originalForeground))
            SetForegroundWindow(originalForeground);
    });
    QWidget other;
    other.setWindowFlag(Qt::WindowStaysOnTopHint);
    other.resize(180, 90);
    other.setWindowTitle("Taskbar click test");
    other.show();
    TaskbarMetrics metrics;
    metrics.setMetrics({TaskMetric::Download, TaskMetric::Upload, TaskMetric::Cpu});
    SystemSample sample;
    sample.download = 64000;
    sample.upload = 2048;
    sample.cpu = 42;
    QTimer refresh;
    QObject::connect(&refresh, &QTimer::timeout, [&] { metrics.setSample(sample); });
    refresh.start(1000);
    metrics.setSample(sample);
    if (!metrics.accessibleDescription().contains("2.0 kb/s"))
        return fail("Expected lowercase kb/s for 2048 bytes per second");
    wait(1400);
    HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    HWND strip = reinterpret_cast<HWND>(metrics.winId());
    HWND normal = reinterpret_cast<HWND>(other.winId());
    POINT outside{20, 20};
    ClientToScreen(normal, &outside);
    const QList<TaskMetric> pair{TaskMetric::Download, TaskMetric::Cpu};
    int singleWidth = 0;
    LONG defaultRight = 0;
    constexpr TaskbarPosition positions[]{TaskbarPosition::Default, TaskbarPosition::Left, TaskbarPosition::Right};
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        metrics.setMetrics(pair, cycle == 1 ? TaskbarRows::Double : TaskbarRows::Single, positions[cycle]);
        wait(450);
        if (!click(outside, normal))
            return fail("Test window unavailable");
        wait(200);
        RECT rect{};
        if (!metrics.isVisible() || !GetWindowRect(strip, &rect))
            return fail("No visible taskbar space");
        const int width = rect.right - rect.left;
        if (cycle == 0)
            defaultRight = rect.right;
        else if ((cycle == 1 && rect.right > defaultRight) || (cycle == 2 && rect.right != defaultRight))
            return fail("Unexpected placement relative to the default free region");
        printf("Placement %d: x=%ld..%ld\n", cycle, rect.left, rect.right);
        if (cycle == 0)
            singleWidth = width;
        else if ((cycle == 1 && width >= singleWidth) || (cycle == 2 && width != singleWidth))
            return fail("Row switch did not reflow the same two metrics");
        const auto image = metrics.grab().toImage();
        for (int y = 0; y < image.height(); ++y)
            if (image.pixelColor(2, y).alpha() || image.pixelColor(image.width() - 3, y).alpha())
                return fail("Taskbar strip has a painted background");
        QPoint glyph(-1, -1);
        for (int y = 0; y < image.height() && glyph.x() < 0; ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x, y).alpha() == 255)
                {
                    glyph = QPoint(x, y);
                    break;
                }
        if (glyph.x() < 0)
            return fail("No opaque metric pixel to verify on screen");
        POINT probe{rect.left + glyph.x(), rect.top + glyph.y()};
        const auto ink = image.pixelColor(glyph);
        const auto expected = RGB(ink.red(), ink.green(), ink.blue());
        if (screenPixel(probe) != expected)
            return fail("Metrics already covered before click");
        if (!click(probe, bar))
            return fail("Click does not pass through to Explorer");
        for (int delay : {50, 200, 1100})
        {
            wait(delay);
            if (!IsWindowVisible(strip) || screenPixel(probe) != expected)
                return fail("Metrics disappeared after taskbar click");
            if (GetForegroundWindow() == strip)
                return fail("Metrics took focus");
        }
    }
    puts("Three taskbar clicks passed through and metrics stayed visible across sample refreshes.");
    return 0;
}
