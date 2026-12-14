#include "systemcharts.h"
#include "ui/panelstyle.h"
#include <QPainter>

namespace SystemCharts
{
namespace
{
constexpr int maxContinuousGapMs = sampleIntervalMs * 5 / 2;

QColor signalColor(Signal signal)
{
    return PanelStyle::tokens().chart[signal];
}
} // namespace

LevelMeter::LevelMeter(Signal signal) : signal(signal)
{
    setFixedSize(64, 64);
}

void LevelMeter::setReading(double value)
{
    reading = value;
    update();
}

void LevelMeter::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF track = QRectF(rect()).adjusted(5, 5, -5, -5);
    p.setPen(QPen(PanelStyle::tokens().chartInactive, 6, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(track, 225 * 16, -270 * 16);
    const auto ink = signalColor(signal);
    if (reading > 0)
    {
        p.setPen(QPen(ink, 6, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(track, 225 * 16, -qRound(270 * 16 * qMin(100., reading) / 100));
    }
    const auto symbol = signal == Memory ? PanelStyle::Glyph::Device
                      : signal == Cpu ? PanelStyle::Glyph::Activity : PanelStyle::Glyph::Panel;
    PanelStyle::icon(symbol, false, ink).paint(&p, rect().adjusted(18, 18, -18, -18));
}

Sparkline::Sparkline(Signal signal)
    : signal(signal), historyMs((signal >= Download ? networkHistorySeconds : resourceHistorySeconds) * 1000)
{
    setMinimumWidth(44);
    setMinimumHeight(signal >= Download ? 32 : 24);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void Sparkline::setProgress(double fraction)
{
    progress = fraction;
    update();
}

void Sparkline::append(double value, qint64 now)
{
    // The first animation frame still ends at the previous sample. Keep
    // the point just before that frame's left edge to draw the crossing segment.
    const bool scrolling = !samples.isEmpty() && now - samples.last().x() <= maxContinuousGapMs;
    const double left = (scrolling ? samples.last().x() : now) - historyMs;
    samples.append(QPointF(now, value));
    while (samples.size() > 1 && samples[1].x() <= left)
        samples.removeFirst();
    if (samples.size() > 1 && samples.first().x() < left &&
        samples[1].x() - samples.first().x() > maxContinuousGapMs)
        samples.removeFirst();
    previousScale = scale;
    if (signal >= Download)
    {
        scale = 1;
        for (const auto &point : samples)
            if (point.x() >= now - historyMs)
                scale = qMax(scale, point.y());
    }
}

void Sparkline::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF plot = QRectF(rect()).adjusted(2, 3, -3, -3);
    const QColor color = signalColor(signal);
    QColor grid = color;
    grid.setAlpha(38);
    p.setPen(QPen(grid, 1, Qt::DotLine));
    for (qreal fraction : {.0, .5, 1.0})
    {
        const qreal y = plot.bottom() - plot.height() * fraction;
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }
    if (samples.isEmpty())
        return;
    p.setClipRect(plot.adjusted(0, -2, 2, 2));
    const auto latest = samples.last();
    const auto prior = samples.value(samples.size() - 2, latest);
    const bool continuous = latest.x() - prior.x() <= maxContinuousGapMs;
    const double fraction = continuous ? progress : 1.;
    const double right = prior.x() + (latest.x() - prior.x()) * fraction;
    const double ceiling = previousScale + (scale - previousScale) * fraction;
    QPolygonF segment;
    auto draw = [&] {
        if (segment.isEmpty())
            return;
        QPolygonF fill = segment;
        fill << QPointF(segment.last().x(), plot.bottom()) << QPointF(segment.first().x(), plot.bottom());
        QColor wash = color;
        wash.setAlpha(66);
        QLinearGradient fillTone(plot.topLeft(), plot.bottomLeft());
        fillTone.setColorAt(0, wash);
        wash.setAlpha(8);
        fillTone.setColorAt(1, wash);
        p.setPen(Qt::NoPen);
        p.setBrush(fillTone);
        p.drawPolygon(fill);
        p.setPen(QPen(color, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(segment);
        p.setBrush(color);
        p.drawEllipse(segment.last(), 1.6, 1.6);
        segment.clear();
    };
    for (int i = 0; i < samples.size(); ++i)
    {
        auto point = samples[i];
        if (i && point.x() - samples[i - 1].x() > maxContinuousGapMs)
            draw();
        if (point.y() < 0)
        {
            draw();
            continue;
        }
        if (i == samples.size() - 1 && prior.y() >= 0)
            point = QPointF(right, prior.y() + (point.y() - prior.y()) * fraction);
        segment << QPointF(plot.right() - (right - point.x()) * plot.width() / historyMs,
                           plot.bottom() - point.y() / ceiling * plot.height());
    }
    draw();
}
} // namespace SystemCharts
