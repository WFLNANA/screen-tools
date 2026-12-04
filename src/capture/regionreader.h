#pragma once

#include <QImage>
#include <QRect>
#include <windows.h>

// Capture only the selected physical pixels, including regions crossing monitor boundaries.
class RegionReader
{
    Q_DISABLE_COPY(RegionReader)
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
    // The returned pixels remain valid until the next read or destruction.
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
