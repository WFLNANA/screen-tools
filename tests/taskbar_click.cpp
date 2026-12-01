#include "taskbarmetrics.h"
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
    wait(1400);
    HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    HWND strip = reinterpret_cast<HWND>(metrics.winId());
    HWND normal = reinterpret_cast<HWND>(other.winId());
    POINT outside{20, 20};
    ClientToScreen(normal, &outside);
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        if (!click(outside, normal))
            return fail("Test window unavailable");
        wait(200);
        RECT rect{};
        if (!metrics.isVisible() || !GetWindowRect(strip, &rect))
            return fail("No visible taskbar space");
        const auto image = metrics.grab().toImage();
        const int y = (rect.bottom - rect.top) / 2;
        POINT probe{rect.left + 3, rect.top + y};
        const auto fill = image.pixelColor(3, image.height() / 2);
        const auto expected = RGB(fill.red(), fill.green(), fill.blue());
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
