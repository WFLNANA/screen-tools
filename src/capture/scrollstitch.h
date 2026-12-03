#pragma once
#include <QImage>
#include <QMap>
#include <QPainter>
#include <QVector>
#include <array>
#include <atomic>
#include <functional>
#include <optional>

class QFileDevice;

enum class Match { Added, Revisited, Unchanged, Unmatched, Limit, ReadFailed };

// Coordinates are document rows relative to the first captured viewport.
// Copies share tiles, which lets the UI paint a stable snapshot during capture.
class StitchedImage
{
    struct Tile { QImage pixels, thumbnail; };
    QMap<int, Tile> tiles;
    int w, h, tileRows;
    int first = 0, end = 0, position = 0;
    bool write(const QImage &frame, int origin, int start, int stop);
    int tileStart(int y) const;

  public:
    explicit StitchedImage(const QImage &frame);
    int width() const { return w; }
    int height() const { return end - first; }
    int firstRow() const { return first; }
    int viewportTop() const { return position - first; }
    int viewportHeight() const { return h; }
    Match merge(const QImage &frame, int displacement);
    void paint(QPainter &p, int top, int bottom, bool preview = false) const;
    QImage result() const;
    bool writePng(QFileDevice &file, const std::function<void(QPainter &)> &annotate,
                  const std::atomic_bool &canceled) const;
};

class ScrollMatcher
{
    struct Row
    {
        std::array<quint8, 48> cells;
        quint64 hash;
    };
    using Rows = QVector<Row>;
    Rows previous;
    static Rows signature(const QImage &frame);
    static double error(const Rows &before, const Rows &after, int shift);
    static std::optional<int> displacement(const Rows &before, const Rows &after);

  public:
    explicit ScrollMatcher(const QImage &first) : previous(signature(first)) {}
    Match append(StitchedImage &canvas, const QImage &frame);
};
