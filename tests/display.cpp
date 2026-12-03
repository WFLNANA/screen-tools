// Compile the production colour controller against a simulated SDR display.
#include <QtCore>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <windows.h>
using Values = std::array<WORD, 768>;
static Values curve{};
static DWORD mockWindowColor = RGB(240, 241, 242);
static bool hdr = false, deny = false;
static void check(bool b, const char *why)
{
    if (!b)
        throw std::runtime_error(why);
}
static LONG sizes(UINT32, UINT32 *p, UINT32 *m)
{
    *p = *m = 1;
    return 0;
}
static LONG fakeQueryPaths(UINT32, UINT32 *, DISPLAYCONFIG_PATH_INFO *p, UINT32 *, DISPLAYCONFIG_MODE_INFO *,
                  DISPLAYCONFIG_TOPOLOGY_ID *)
{
    *p = {};
    return 0;
}
static LONG deviceInfo(DISPLAYCONFIG_DEVICE_INFO_HEADER *h)
{
    if (h->type == DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME)
        wcscpy_s(reinterpret_cast<DISPLAYCONFIG_SOURCE_DEVICE_NAME *>(h)->viewGdiDeviceName, L"MockScreen");
    else if (h->type == DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME)
        wcscpy_s(reinterpret_cast<DISPLAYCONFIG_TARGET_DEVICE_NAME *>(h)->monitorDevicePath, L"display-test");
    else
        reinterpret_cast<DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO *>(h)->advancedColorEnabled = hdr;
    return 0;
}
static BOOL getRamp(HDC, void *dest)
{
    memcpy(dest, curve.data(), sizeof curve);
    return TRUE;
}
static BOOL setRamp(HDC, void *src)
{
    if (!deny)
        memcpy(curve.data(), src, sizeof curve);
    return TRUE;
}
static BOOL setColor(int, const int *, const COLORREF *value)
{
    mockWindowColor = *value;
    return TRUE;
}
#define GetDisplayConfigBufferSizes sizes
#define QueryDisplayConfig fakeQueryPaths
#define DisplayConfigGetDeviceInfo deviceInfo
#define CreateDCW(...) reinterpret_cast<HDC>(1)
#define DeleteDC(...) TRUE
#define GetDeviceGammaRamp getRamp
#define SetDeviceGammaRamp setRamp
#define GetSysColor(...) mockWindowColor
#define SetSysColors setColor
#include "display/eyes.cpp"

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("DeskToolsTests");
    app.setApplicationName(QUuid::createUuid().toString(QUuid::Id128));
    QStandardPaths::setTestModeEnabled(true);
    try
    {
        for (int c = 0; c < 3; c++)
            for (int n = 0; n < 256; n++)
                curve[c * 256 + n] = n * 257;
        auto original = curve;
        DWORD originalColor = mockWindowColor;
        Eyes e;
        for (int i = 1; i <= 5; i++)
        {
            check(e.gamma(i).isEmpty(), "apply");
            check(curve[767] < original[767] && curve[511] == original[511], "blue");
        }
        check(e.green(true).isEmpty() && mockWindowColor == RGB(204, 232, 207), "green");
        Eyes restarted;
        check(restarted.reset().isEmpty() && curve == original && mockWindowColor == originalColor, "crash restore");
        check(e.gamma(0).isEmpty(), "clear old state");
        check(e.gamma(3).isEmpty(), "apply before display reset");
        const auto filtered = curve;
        curve = {};
        check(!e.gamma(3).isEmpty() && e.hasGamma(), "keep the original curve while the display wakes");
        curve = original;
        check(e.gamma(3).isEmpty() && curve == filtered, "reapply after Windows restores the original display curve");
        check(e.gamma(0).isEmpty() && curve == original, "restore original curve after display recovery");
        check(e.gamma(3).isEmpty(), "apply before external");
        curve[333]--;
        auto external = curve;
        check(!e.gamma(4).isEmpty() && curve == external, "preserve external");
        check(!e.gamma(5).isEmpty() && curve == external, "respect external ownership");
        e.allowGammaRetry();
        check(e.gamma(5).isEmpty() && curve != external, "explicitly enabling again works without restarting");
        check(e.gamma(0).isEmpty() && curve == external, "restore the new baseline after manual re-enable");
        check(e.green(true).isEmpty(), "green on");
        mockWindowColor = originalColor;
        check(e.green(true).isEmpty() && mockWindowColor == RGB(204, 232, 207), "reapply green after a system reset");
        mockWindowColor = RGB(19, 22, 30);
        check(!e.green(true).isEmpty() && mockWindowColor == RGB(19, 22, 30), "do not overwrite an external window color");
        e.green(false);
        check(mockWindowColor == RGB(19, 22, 30), "external mockWindowColor");
        hdr = true;
        check(!e.gamma(3).isEmpty() && curve == external, "skip HDR");
        hdr = false;
        deny = true;
        check(!e.gamma(2).isEmpty() && curve == external, "silent driver failure");
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).removeRecursively();
        puts("PASS: 5 levels, crash restore, display recovery, manual re-enable, external ownership, green, HDR, silent failure");
        return 0;
    }
    catch (const std::exception &e)
    {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
