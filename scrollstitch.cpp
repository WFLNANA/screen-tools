#include "scrollstitch.h"
#include <QFileDevice>
#include <QHash>
#include <QScopeGuard>
#include <algorithm>
#include <cstring>
#include <limits>
#include <wincodec.h>
#include <wrl/implements.h>

namespace
{
using Microsoft::WRL::ComPtr;

// Let the WIC encoder write straight into the caller's atomic save file.
class PngStream final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                            IStream>
{
    QFileDevice &file;

  public:
    explicit PngStream(QFileDevice &file) : file(file) {}

    HRESULT STDMETHODCALLTYPE Write(const void *data, ULONG size, ULONG *written) override
    {
        const auto bytes = file.write(static_cast<const char *>(data), size);
        if (written)
            *written = ULONG(qMax<qint64>(0, bytes));
        return bytes == size ? S_OK : STG_E_WRITEFAULT;
    }

    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER offset, DWORD from, ULARGE_INTEGER *position) override
    {
        qint64 start = 0;
        switch (from)
        {
        case STREAM_SEEK_SET: break;
        case STREAM_SEEK_CUR: start = file.pos(); break;
        case STREAM_SEEK_END: start = file.size(); break;
        default: return STG_E_INVALIDFUNCTION;
        }
        if (start < 0 || offset.QuadPart < -start || offset.QuadPart > std::numeric_limits<qint64>::max() - start ||
            !file.seek(start + offset.QuadPart))
            return STG_E_SEEKERROR;
        if (position)
            position->QuadPart = file.pos();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Stat(STATSTG *stat, DWORD flags) override
    {
        *stat = {};
        stat->type = STGTY_STREAM;
        stat->cbSize.QuadPart = file.size();
        stat->grfMode = STGM_WRITE;
        return flags == STATFLAG_NONAME ? S_OK : STG_E_INVALIDFLAG;
    }

    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return file.flush() ? S_OK : STG_E_WRITEFAULT; }
    HRESULT STDMETHODCALLTYPE Read(void *, ULONG, ULONG *) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Clone(IStream **) override { return E_NOTIMPL; }
};
}

StitchedImage::StitchedImage(const QImage &frame)
    : w(frame.width()), h(frame.height()), tileRows(qBound(1, 262144 / qMax(1, w), 128))
{
    if (!frame.isNull() && write(frame, 0, 0, h))
        end = h;
}

int StitchedImage::tileStart(int y) const
{
    const int remainder = y % tileRows;
    return y - (remainder < 0 ? remainder + tileRows : remainder);
}

bool StitchedImage::write(const QImage &frame, int origin, int start, int stop)
{
    for (int y = start; y < stop;)
    {
        const int base = tileStart(y);
        auto &tile = tiles[base];
        if (tile.pixels.isNull())
        {
            tile.pixels = QImage(w, tileRows, QImage::Format_RGB32);
            tile.pixels.fill(Qt::white);
        }
        if (tile.pixels.isNull())
            return false;
        const int count = qMin(stop - y, base + tileRows - y);
        for (int n = 0; n < count; ++n)
            std::memcpy(tile.pixels.scanLine(y + n - base), frame.constScanLine(y + n - origin), size_t(w) * 4);
        if (w > 512)
            tile.thumbnail = tile.pixels.scaled(512, tileRows, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        y += count;
    }
    return true;
}

Match StitchedImage::merge(const QImage &frame, int shift)
{
    const int y = position + shift;
    const int nextFirst = qMin(y, first), nextEnd = qMax(end, y + h);
    if (nextEnd - nextFirst > 32000 || qint64(nextEnd - nextFirst) * w > 40000000)
        return Match::Limit;
    if (nextFirst == first && nextEnd == end)
    {
        position = y;
        return Match::Revisited;
    }
    // Place the seam inside the overlap, keeping sticky headers/footers at the outer ends.
    const bool above = y < first;
    const int seam = above ? first + (y + h - first) / 2 : y + (end - y) / 2;
    if (!write(frame, y, above ? y : seam, above ? seam : y + h))
        return Match::Limit;
    first = nextFirst;
    end = nextEnd;
    position = y;
    return Match::Added;
}

void StitchedImage::paint(QPainter &p, int top, int bottom, bool preview) const
{
    const int start = first + qMax(0, top), stop = first + qMin(height(), bottom);
    for (auto it = tiles.lowerBound(tileStart(start)); it != tiles.cend() && it.key() < stop; ++it)
    {
        const int y = qMax(start, it.key()), last = qMin(stop, it.key() + tileRows);
        const auto &tile = it.value();
        const QImage &image = preview && !tile.thumbnail.isNull() ? tile.thumbnail : tile.pixels;
        p.drawImage(QRect(0, y - first, w, last - y), image, QRect(0, y - it.key(), image.width(), last - y));
    }
}

QImage StitchedImage::result() const
{
    QImage out(w, height(), QImage::Format_RGB32);
    if (!out.isNull())
    {
        QPainter p(&out);
        paint(p, 0, height());
    }
    return out;
}

bool StitchedImage::writePng(QFileDevice &file, const std::function<void(QPainter &)> &annotate,
                              const std::atomic_bool &canceled) const
{
    if (canceled || w <= 0 || height() <= 0)
        return false;
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE)
        return false;
    const auto releaseApartment = qScopeGuard([apartment] {
        if (SUCCEEDED(apartment))
            CoUninitialize();
    });
    const auto stream = Microsoft::WRL::Make<PngStream>(file);
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    if (!stream || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(UINT(w), UINT(height()))) || FAILED(frame->SetPixelFormat(&format)) ||
        format != GUID_WICPixelFormat24bppBGR)
        return false;

    QImage strip(w, qMin(tileRows, height()), QImage::Format_RGB32);
    if (strip.isNull())
        return false;
    for (int top = 0; top < height(); top += strip.height())
    {
        if (canceled)
            return false;
        const int rows = qMin(strip.height(), height() - top);
        {
            QPainter p(&strip);
            p.translate(0, -top);
            paint(p, top, top + rows);
            // Annotations belong to the original selection, in document coordinates.
            if (annotate && top < h - first && top + rows > -first)
            {
                p.translate(0, -first);
                annotate(p);
            }
        }
        auto bgr = strip.convertToFormat(QImage::Format_BGR888);
        if (bgr.isNull() || FAILED(frame->WritePixels(UINT(rows), UINT(bgr.bytesPerLine()),
                                                      UINT(rows * bgr.bytesPerLine()), bgr.bits())))
            return false;
    }
    return !canceled && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

ScrollMatcher::Rows ScrollMatcher::signature(const QImage &frame)
{
    Rows rows(frame.height());
    // Distributed probes preserve row detail without rescaling the entire desktop frame.
    std::array<std::array<int, 4>, 48> probes;
    for (int col = 0; col < int(probes.size()); ++col)
        for (int k = 0; k < 4; ++k)
            probes[col][k] = (2 * (col * 4 + k) + 1) * qint64(frame.width()) / (8 * probes.size());
    for (int y = 0; y < frame.height(); ++y)
    {
        auto *line = reinterpret_cast<const QRgb *>(frame.constScanLine(y));
        auto &row = rows[y];
        row.hash = 14695981039346656037ull;
        for (int col = 0; col < int(probes.size()); ++col)
        {
            const auto &x = probes[col];
            row.cells[col] = (qGray(line[x[0]]) + qGray(line[x[1]]) + qGray(line[x[2]]) + qGray(line[x[3]])) / 4;
            row.hash = (row.hash ^ row.cells[col]) * 1099511628211ull;
        }
    }
    return rows;
}

double ScrollMatcher::error(const Rows &before, const Rows &after, int shift)
{
    if (shift < 0)
        return error(after, before, -shift);
    const int h = int(before.size()), margin = h / 12, end = h - margin - shift;
    const int step = qMax(1, (end - margin) / 44);
    int sum = 0, count = 0;
    for (int y = margin; y < end; y += step)
    {
        const auto &a = before[y + shift].cells, &b = after[y].cells;
        for (int col = 1; col < int(a.size()) - 1; ++col)
            sum += qAbs(int(a[col]) - b[col]);
        count += int(a.size()) - 2;
    }
    return count ? double(sum) / count : 255.;
}

std::optional<int> ScrollMatcher::displacement(const Rows &before, const Rows &after)
{
    if (std::equal(before.begin(), before.end(), after.begin(), [](const Row &a, const Row &b) {
            return a.hash == b.hash;
        }))
        return 0;
    const int h = int(before.size()), margin = h / 12, limit = h * 3 / 4;
    const auto anchor = [](const Rows &r, int y) {
        return (r[y].hash * 31 + r[y + 1].hash) * 31 + r[y + 2].hash;
    };
    QHash<quint64, int> locations;
    locations.reserve(h);
    for (int y = margin; y + 2 < h - margin; ++y)
    {
        int &entry = locations[anchor(before, y)];
        entry = entry == 0 ? y + 1 : -1;
    }
    QVector<int> votes(2 * limit + 1);
    for (int y = margin; y + 2 < h - margin; ++y)
    {
        const int prior = locations.value(anchor(after, y)) - 1;
        if (prior >= 0 && qAbs(prior - y) <= limit)
            ++votes[limit + prior - y];
    }
    const int peak = int(std::max_element(votes.begin(), votes.end()) - votes.begin());
    const int bestVotes = votes[peak];
    votes[peak] = 0;
    if (bestVotes >= 6 && bestVotes > 2 * *std::max_element(votes.begin(), votes.end()) &&
        error(before, after, peak - limit) < 4.)
        return peak - limit;

    // Antialiasing and animations can invalidate exact hashes. Verify competing
    // signed offsets against sampled pixels and reject ambiguous repeated patterns.
    const double still = error(before, after, 0);
    if (still < .4)
        return 0;
    QVector<double> scores(2 * limit + 1);
    for (int d = -limit; d <= limit; ++d)
        scores[d + limit] = error(before, after, d);
    const int best = int(std::min_element(scores.begin(), scores.end()) - scores.begin());
    if (best == limit || scores[best] > 3.5 || scores[best] + .3 >= still * .8)
        return {};
    for (int i = 0; i < scores.size(); ++i)
        if (qAbs(i - best) > 2 && scores[i] <= scores[best] * 1.12 + .09)
            return {};
    return best - limit;
}

Match ScrollMatcher::append(StitchedImage &canvas, const QImage &frame)
{
    if (frame.isNull() || frame.width() != canvas.width() || frame.height() != previous.size())
        return Match::ReadFailed;
    auto next = signature(frame);
    auto shift = displacement(previous, next);
    if (!shift)
        return Match::Unmatched;
    if (!*shift)
        return Match::Unchanged;
    auto updated = canvas;
    const auto result = updated.merge(frame, *shift);
    if (result != Match::Limit)
    {
        canvas = std::move(updated);
        previous = std::move(next);
    }
    return result;
}
