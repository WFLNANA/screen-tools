#include "monitorview.h"
#include "ui/panelstyle.h"
#include <cmath>

namespace Monitor
{
namespace
{
enum Unit
{
    Percent,
    Rate,
    Bytes,
    MHz,
    Celsius,
    Watt,
    Time
};
struct Definition
{
    const char *key, *name, *help;
    Unit unit;
    int color;
};
constexpr Definition definitions[] = {{"cpu", "CPU", "处理器总使用率", Percent, 0},
                                      {"gpu", "GPU", "最繁忙的图形引擎", Percent, 1},
                                      {"ram", "内存", "物理内存使用率", Percent, 2},
                                      {"down", "下载", "活动物理网卡合计", Rate, 3},
                                      {"up", "上传", "活动物理网卡合计", Rate, 4},
                                      {"cpuMHz", "CPU 频率", "Windows 报告的处理器频率", MHz, 0},
                                      {"usedRam", "已用内存", "已使用的物理内存", Bytes, 2},
                                      {"freeRam", "可用内存", "尚可使用的物理内存", Bytes, 3},
                                      {"vram", "专用显存", "各显卡专用显存用量合计", Bytes, 3},
                                      {"shared", "共享显存", "各显卡占用的系统内存合计", Bytes, 0},
                                      {"render", "3D", "最繁忙的 3D 引擎", Percent, 1},
                                      {"encode", "视频编码", "最繁忙的视频编码引擎", Percent, 2},
                                      {"decode", "视频解码", "最繁忙的视频解码引擎", Percent, 4},
                                      {"temp", "GPU 温度", "首张 NVIDIA 显卡的核心温度", Celsius, 1},
                                      {"power", "GPU 功耗", "首张 NVIDIA 显卡的功耗", Watt, 4},
                                      {"fan", "GPU 风扇", "首张 NVIDIA 显卡的风扇转速百分比", Percent, 3},
                                      {"gpuMHz", "GPU 频率", "首张 NVIDIA 显卡的图形时钟", MHz, 0},
                                      {"disk", "磁盘活动", "所有物理磁盘的平均活动时间占比", Percent, 2},
                                      {"read", "磁盘读取", "所有物理磁盘的读取速率合计", Rate, 0},
                                      {"write", "磁盘写入", "所有物理磁盘的写入速率合计", Rate, 1},
                                      {"drive", "系统盘", "系统卷空间使用率", Percent, 4},
                                      {"space", "剩余空间", "系统卷剩余容量", Bytes, 3},
                                      {"battery", "电池", "电池剩余电量", Percent, 2},
                                      {"uptime", "运行时间", "自 Windows 启动以来的时长", Time, 0}};
static_assert(std::size(definitions) == Count);

QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
                            a.blueF() * (1 - t) + b.blueF() * t);
}

struct Grid
{
    int cells, columns, w, h, padding;
    bool footer;
    int gap = 0;
    double zoom = 1;
    int rows() const { return (cells + columns - 1) / columns; }
    QSize size() const
    {
        return {columns * w + (columns - 1) * gap + padding * 2,
                rows() * h + (rows() - 1) * gap + padding * 2 + (footer ? 40 + gap : 0)};
    }
    QRectF cell(int i) const
    {
        int row = i / columns, col = i % columns;
        const int rowCount = qMin(columns, cells - row * columns);
        return {padding + (col + (columns - rowCount) * .5) * (w + gap), double(padding + row * (h + gap)), double(w),
                double(h)};
    }
};

bool compact(Metric m)
{
    return m <= Ram || m == Render || m == Battery;
}

Grid baseGrid(const Options &o, int style)
{
    int n = int(o.items.size());
    // Preserve the original network footer when the two rates finish the list.
    bool footer = (style == Gauges || style == Trends || style == Orbit || style == Layers) && n >= 3 &&
                  o.items[n - 2] == Down && o.items[n - 1] == Up;
    if (footer)
        n -= 2;
    const bool narrow = std::all_of(o.items.begin(), o.items.begin() + n, compact);
    switch (style)
    {
    case Strip:
        return {n, qMin(n, 5), narrow ? 100 : 144, 44, 0, false};
    case Gauges:
        return {n, qMin(n, 5), qMax(narrow ? 100 : 124, footer ? 288 / n : 0), 100, 4, footer};
    case Trends:
        return {n, (n + 7) / 8, narrow ? 290 : 344, 36, 4, footer};
    case Orbit: {
        int groups = (n + 3) / 4;
        return {groups, groups >= 3 ? 2 : 1, 334, 152, 4, footer};
    }
    case Segments:
        return {n, (n + 7) / 8, 312, 38, 7, false};
    case Tiles:
        return {n, n > 12 ? 4 : n > 4 ? 3 : qMin(n, 2), 144, 96, 4, false};
    case Capsules:
        return {n, qMin(n, n > 9 ? 4 : 3), narrow ? 124 : 184, 46, 0, false};
    case Dial:
        return {n, qMin(n, n > 12 ? 4 : 3), 156, 136, 5, false};
    case Ridges:
        return {n, (n + 5) / 6, 336, 75, 6, false};
    case Matrix:
        return {n, (n + 6) / 7, 280, 64, 6, false};
    case Layers: {
        int groups = (n + 2) / 3;
        return {groups, groups > 2 ? 2 : 1, 348, 155, 4, footer};
    }
    case Spectrum:
        return {n, qMin(n, n > 12 ? 4 : 3), 160, 128, 4, false};
    default:
        Q_UNREACHABLE();
    }
}

bool separate(int style)
{
    return style == Tiles || style == Capsules;
}

Grid layout(const Options &o, int style)
{
    auto g = baseGrid(o, style);
    g.gap = o.spacing;
    if (!separate(style))
        g.padding += (o.spacing + 1) / 2;
    // Leave room for larger labels without magnifying the graphics by the full type ratio.
    g.zoom = 1 + qMax(0, o.fontSize - 16) / 24.;
    return g;
}

double radiusFor(QRectF rect, const Options &o, int style)
{
    const int natural = style == Strip ? 13 : style == Tiles ? 15 : style == Capsules ? 20 : 18;
    return qMin<double>(o.radius == -1 ? natural : o.radius, qMin(rect.width(), rect.height()) * .5);
}

QRectF tilePanel(QRectF r)
{
    return r.adjusted(3, 3, -3, -3);
}
} // namespace

QString title(Metric m)
{
    return QString::fromUtf8(definitions[m].name);
}
QString description(Metric m)
{
    return QString::fromUtf8(definitions[m].help);
}

Options Options::load()
{
    QSettings s;
    s.beginGroup("monitor/desktop");
    return read(s);
}

Options Options::read(QSettings &s)
{
    Options o;
    o.scale = qBound(65, s.value("scale", 100).toInt(), 200);
    o.opacity = qBound(20, s.value("opacity", 100).toInt(), 100);
    o.backgroundOpacity = qBound(0, s.value("fill", 100).toInt(), 100);
    o.palette = qBound(0, s.value("palette", 0).toInt(), int(paletteNames.size() - 1));
    o.fontFamily = s.value("fontFamily").toString();
    o.fontSize = qBound(10, s.value("fontSize", 16).toInt(), 32);
    o.radius = qBound(-1, s.value("radius", -1).toInt(), 48);
    o.spacing = qBound(0, s.value("spacing", 0).toInt(), 32);
    o.borderWidth = qBound(0, s.value("borderWidth", 1).toInt(), 6);
    o.blur = s.value("blur", false).toBool();
    o.border = s.value("border").value<QColor>();
    o.snap = s.value("snap", true).toBool();
    o.pinned = s.value("pinned", true).toBool();
    o.through = s.value("through", false).toBool();
    o.surface = s.value("surface").value<QColor>();
    o.text = s.value("text").value<QColor>();
    o.accent = s.value("accent").value<QColor>();
    QList<Metric> selected;
    for (const auto &key : s.value("items").toStringList())
        for (int i = 0; i < Count; ++i)
            if (key == definitions[i].key && !selected.contains(Metric(i)))
                selected << Metric(i);
    if (!selected.isEmpty())
        o.items = selected;
    for (int i = 0; i < Count; ++i)
        o.inks[i] = s.value(QString("ink/") + definitions[i].key).value<QColor>();
    return o;
}

void Options::save() const
{
    QSettings s;
    s.beginGroup("monitor/desktop");
    write(s);
}

void Options::write(QSettings &s) const
{
    s.setValue("scale", scale);
    s.setValue("opacity", opacity);
    s.setValue("fill", backgroundOpacity);
    s.setValue("palette", palette);
    s.setValue("fontFamily", fontFamily);
    s.setValue("fontSize", fontSize);
    s.setValue("radius", radius);
    s.setValue("spacing", spacing);
    s.setValue("borderWidth", borderWidth);
    s.setValue("border", border);
    s.setValue("blur", blur);
    s.setValue("snap", snap);
    s.setValue("pinned", pinned);
    s.setValue("through", through);
    s.setValue("surface", surface);
    s.setValue("text", text);
    s.setValue("accent", accent);
    QStringList keys;
    for (auto m : items)
        keys << definitions[m].key;
    s.setValue("items", keys);
    for (int i = 0; i < Count; ++i)
        s.setValue(QString("ink/") + definitions[i].key, inks[i]);
}

Colors colors(const Options &o)
{
    const auto &t = PanelStyle::tokens();
    const QColor backgrounds[]{PanelStyle::cardFill(t, PanelStyle::darkTheme()), "#101e33", "#f8fafc", "#102a26",
                               "#2d211b"};
    const QColor texts[]{t.text, "#eff6ff", "#182536", "#f1fff7", "#fff4e2"};
    Colors c;
    c.surface = o.surface.isValid() ? o.surface : backgrounds[o.palette];
    c.text = o.text.isValid() ? o.text : texts[o.palette];
    bool dark = c.surface.lightnessF() < .5;
    if (!o.text.isValid() && dark != (c.text.lightnessF() > .5))
        c.text = dark ? QColor("#f7fbff") : QColor("#142238");
    c.muted = mix(c.text, c.surface, .22);
    c.rule = mix(c.surface, c.text, .13);
    const QColor night[]{"#76baff", "#ffa877", "#5de0b0", "#60d6ee", "#f8d16c"};
    const QColor day[]{"#266be0", "#da651e", "#098567", "#1188ac", "#b07a00"};
    for (int i = 0; i < Count; ++i)
    {
        int index = definitions[i].color;
        if (o.palette == 3)
            index = (index + 2) % 5;
        if (o.palette == 4)
            index = (index + 4) % 5;
        QColor base = (dark ? night : day)[index];
        if (o.palette == 0 && !o.surface.isValid() && i <= Up)
            base = t.chart[std::array<int, 5>{1, 2, 0, 3, 4}[i]];
        c.inks[i] = o.inks[i].isValid() ? o.inks[i] : o.accent.isValid() ? o.accent : base;
    }
    return c;
}

void View::append(const SystemSample &s, qint64 now)
{
    latest = s;
    if (s.warmingUp || (!history.isEmpty() && now - history.last().time > 2500))
        history.clear();
    history.append(Frame{now,
                         {s.cpu,
                          s.gpu,
                          s.memory,
                          s.download,
                          s.upload,
                          s.cpuMHz,
                          s.totalBytes ? double(s.usedBytes) : -1,
                          s.totalBytes ? double(s.totalBytes - s.usedBytes) : -1,
                          s.gpuDedicated,
                          s.gpuShared,
                          s.gpu3d,
                          s.gpuEncode,
                          s.gpuDecode,
                          s.temperature,
                          s.watts,
                          s.fan,
                          s.gpuMHz,
                          s.diskBusy,
                          s.diskRead,
                          s.diskWrite,
                          s.driveTotal > 0 && s.driveFree >= 0 ? 100 * (1 - s.driveFree / s.driveTotal) : -1,
                          s.driveFree,
                          s.battery,
                          s.uptime}});
    while (history.size() > 1 && history.first().time < now - 30000)
        history.removeFirst();
}

QString View::value(Metric m) const
{
    const double v = history.isEmpty() ? -1 : history.last().values[m];
    if (v < 0)
        return "—";
    switch (definitions[m].unit)
    {
    case Rate:
    case Bytes:
        return QLocale::c()
                   .formattedDataSize(qRound64(v), 1, QLocale::DataSizeIecFormat)
                   .replace(" bytes", " B")
                   .replace(" byte", " B") +
               (definitions[m].unit == Rate ? "/s" : "");
    case MHz:
        return v < 1000 ? QString::number(qRound(v)) + " MHz" : QString::number(v / 1000, 'f', 2) + " GHz";
    case Celsius:
        return QString::number(qRound(v)) + " °C";
    case Watt:
        return QString::number(v, 'f', 1) + " W";
    case Time: {
        const int minutes = int(v / 60);
        return QString("%1h %2m").arg(minutes / 60).arg(minutes % 60, 2, 10, QChar('0'));
    }
    case Percent:
        return QString::number(qRound(v)) + "%";
    }
    Q_UNREACHABLE();
}

double View::normalized(Metric m, double v) const
{
    if (v < 0)
        return -1;
    double max = 0;
    if (definitions[m].unit == Percent || m == Temperature)
        max = 100;
    if (m == UsedRam || m == FreeRam)
        max = double(latest.totalBytes);
    if (m == Dedicated)
        max = double(latest.dedicatedCapacity);
    if (m == DriveFree)
        max = latest.driveTotal;
    if (max <= 0)
        for (auto &frame : history)
            max = qMax(max, frame.values[m]);
    return qBound(0., v / qMax(1., max), 1.);
}

QString View::summary(const Options &o) const
{
    QStringList result;
    for (auto m : o.items)
        result << title(m) + " " + value(m);
    return result.join("，");
}

QSize View::extent(const Options &o, int style) const
{
    auto grid = layout(o, style);
    return grid.size() * grid.zoom;
}

QPainterPath View::silhouette(const Options &o, int style) const
{
    const auto grid = layout(o, style);
    QPainterPath path;
    auto add = [&](QRectF r) {
        const double radius = radiusFor(r, o, style);
        path.addRoundedRect(r, radius, radius);
    };
    if (separate(style))
    {
        for (int i = 0; i < grid.cells; ++i)
            add(tilePanel(grid.cell(i)));
    }
    else
        add(QRectF(QPointF(), grid.size()));
    return QTransform::fromScale(grid.zoom, grid.zoom).map(path);
}

void View::paint(QPainter &p, const Options &o, int style) const
{
    const Grid g = layout(o, style);
    const auto c = colors(o);
    const auto bounds = QRectF(QPointF(), g.size());
    p.save();
    p.scale(g.zoom, g.zoom);
    QFont base = p.font();
    if (!o.fontFamily.isEmpty())
        base.setFamily(o.fontFamily);
    p.setRenderHint(QPainter::Antialiasing);
    auto write = [&](QRectF rect, const QString &text, QColor color, int pixels, QFont::Weight weight = QFont::Normal,
                     Qt::Alignment align = Qt::AlignLeft) {
        auto font = base;
        pixels = qMax(8, qRound(pixels * o.fontSize / (16. * g.zoom)));
        font.setPixelSize(pixels);
        font.setWeight(weight);
        while (pixels > 8)
        {
            const QFontMetricsF fm(font);
            if (fm.horizontalAdvance(text) <= rect.width() && fm.height() <= rect.height() + 2)
                break;
            font.setPixelSize(--pixels);
        }
        p.setFont(font);
        p.setPen(color);
        p.drawText(rect, align | Qt::AlignVCenter, p.fontMetrics().elidedText(text, Qt::ElideRight, int(rect.width())));
    };
    auto rounded = [&](QRectF rect, QColor color, double radius) {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(rect, radius, radius);
    };
    const double fillOpacity = (o.blur ? .65 : 1.) * o.backgroundOpacity / 100.;
    auto panel = [&](QRectF rect, QColor tint) {
        const double radius = radiusFor(rect, o, style);
        p.save();
        p.setOpacity(p.opacity() * fillOpacity);
        QLinearGradient wash(rect.topLeft(), rect.bottomRight());
        wash.setColorAt(0, mix(c.surface, tint, .095));
        wash.setColorAt(1, c.surface);
        p.setBrush(wash);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(rect, radius, radius);
        p.restore();
        if (o.borderWidth)
        {
            const double inset = o.borderWidth * .5;
            const double r = qMax(0., radius - inset);
            p.save();
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(o.border.isValid() ? o.border : c.rule, o.borderWidth));
            p.drawRoundedRect(rect.adjusted(inset, inset, -inset, -inset), r, r);
            p.restore();
        }
    };
    auto fraction = [&](Metric m) { return history.isEmpty() ? -1. : normalized(m, history.last().values[m]); };
    auto arc = [&](QRectF ring, Metric m, int start, int angle, double weight) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(c.rule, weight, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(ring, start * 16, -angle * 16);
        double level = fraction(m);
        if (level > 0)
        {
            p.setPen(QPen(c.inks[m], weight, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(ring, start * 16, -qRound(angle * 16 * level));
        }
    };
    auto trend = [&](QRectF area, Metric m) {
        QPolygonF path;
        auto draw = [&] {
            if (path.isEmpty())
                return;
            auto fill = path;
            fill << QPointF(path.last().x(), area.bottom()) << QPointF(path.first().x(), area.bottom());
            auto color = c.inks[m];
            QLinearGradient wash(area.topLeft(), area.bottomLeft());
            color.setAlpha(88);
            wash.setColorAt(0, color);
            color.setAlpha(5);
            wash.setColorAt(1, color);
            p.setPen(Qt::NoPen);
            p.setBrush(wash);
            p.drawPolygon(fill);
            p.setPen(QPen(c.inks[m], 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(path);
            p.setPen(Qt::NoPen);
            p.setBrush(c.inks[m]);
            p.drawEllipse(path.last(), 2.1, 2.1);
            path.clear();
        };
        for (auto &frame : history)
        {
            double n = normalized(m, frame.values[m]);
            if (n < 0)
            {
                draw();
                continue;
            }
            path << QPointF(area.right() - (history.last().time - frame.time) * area.width() / 30000.,
                            area.bottom() - n * area.height());
        }
        draw();
    };

    if (!separate(style))
        panel(bounds, c.inks[o.items.first()]);
    int total = int(o.items.size()) - (g.footer ? 2 : 0);
    for (int i = 0; i < g.cells; ++i)
    {
        p.save();
        const int w = g.w, h = g.h;
        const int col = i % g.columns;
        p.translate(g.cell(i).topLeft());
        const QRectF cell(0, 0, w, h);
        if (style == Layers)
        {
            const int first = i * total / g.cells, end = (i + 1) * total / g.cells;
            const double slot = (w - 24.) / (end - first);
            const QRectF plot(16, 69, w - 32., 68);
            p.setPen(QPen(c.rule, 1, Qt::DotLine));
            for (int j = 0; j <= 4; ++j)
            {
                const double y = plot.top() + j * plot.height() / 4;
                p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            }
            for (int j = first; j < end; ++j)
            {
                const auto metric = o.items.at(j);
                const double x = 15 + slot * (j - first);
                rounded({x, 17, 8, 8}, c.inks[metric], 4);
                write({x + 14, 9, slot - 20, 22}, title(metric), c.muted, 12, QFont::Medium);
                write({x, 28, slot - 6, 29}, value(metric), c.text, 21, QFont::DemiBold);
                trend(plot, metric);
            }
            p.restore();
            continue;
        }
        if (style == Orbit)
        {
            const int first = i * total / g.cells, end = (i + 1) * total / g.cells;
            for (int k = 0; k < 48; ++k)
            {
                p.save();
                p.translate(77, 76);
                p.rotate(7.5 * k);
                rounded({-.65, -69, 1.3, k % 4 == 0 ? 5. : 2.5}, c.muted, 1);
                p.restore();
            }
            for (int j = first; j < end; ++j)
            {
                Metric m = o.items[j];
                double r = 58 - (j - first) * 12;
                arc({77 - r, 76 - r, 2 * r, 2 * r}, m, 90, 350, 7.5);
                double y = 76 + (j - (first + end - 1) * .5) * 33;
                rounded({158, y - 4, 8, 8}, c.inks[m], 4);
                write({174, y - 14, 62, 28}, title(m), c.muted, 12);
                write({235, y - 14, 85, 28}, value(m), c.text, 17, QFont::DemiBold, Qt::AlignRight);
            }
            PanelStyle::icon(PanelStyle::Glyph::Activity, false, c.inks[o.items[first]])
                .paint(&p, QRect(65, 64, 24, 24));
            p.restore();
            continue;
        }

        Metric m = o.items[i];
        const auto ink = c.inks[m];
        const auto name = title(m), reading = value(m);
        const auto n = fraction(m);
        switch (style)
        {
        case Strip:
            if (col)
                rounded({0, 12, 1, 20}, c.rule, 0);
            rounded({11, 16, 4, 12}, ink, 2);
            write({21, 0, w * .35, 44}, name, c.muted, 12);
            write({w * .5, 0, w * .5 - 9, 44}, reading, c.text, 15, QFont::DemiBold, Qt::AlignRight);
            break;
        case Gauges: {
            const QRectF ring(w / 2. - 33, 12, 66, 66);
            arc(ring, m, 225, 270, 5);
            write(ring.adjusted(4, 0, -4, 0), reading, c.text, 18, QFont::DemiBold, Qt::AlignCenter);
            write({5, 75, w - 10., 21}, name, c.muted, 13, QFont::Medium, Qt::AlignCenter);
            break;
        }
        case Trends: {
            rounded({10, 12, 4, 12}, ink, 2);
            const double x = w > 300 ? 166 : 102;
            write({21, 0, x * .4, 36}, name, c.muted, 12);
            write({22 + x * .4, 0, x * .6 - 12, 36}, reading, c.text, 15, QFont::DemiBold, Qt::AlignRight);
            const QRectF plot(x + 24, 6, w - x - 40, 24);
            rounded({plot.x(), plot.bottom(), plot.width(), 1}, c.rule, 0);
            trend(plot, m);
            break;
        }
        case Segments: {
            write({9, 0, 64, 38}, name, c.muted, 12, QFont::Medium);
            for (int k = 0; k < 22; ++k)
                rounded({75. + k * 6.5, 11, 4.3, 16}, k < n * 22 ? mix(ink, c.text, .22 * k / 22) : c.rule, 1.8);
            write({220, 0, 82, 38}, reading, c.text, 16, QFont::DemiBold, Qt::AlignRight);
            break;
        }
        case Tiles:
            panel(tilePanel(cell), ink);
            if (o.backgroundOpacity > 0)
            {
                p.save();
                QPainterPath clip;
                const auto r = radiusFor(tilePanel(cell), o, style);
                clip.addRoundedRect(tilePanel(cell), r, r);
                p.setClipPath(clip);
                p.setOpacity(p.opacity() * fillOpacity);
                QRadialGradient glow(126, 20, 86);
                auto wash = ink;
                wash.setAlpha(46);
                glow.setColorAt(0, wash);
                wash.setAlpha(0);
                glow.setColorAt(1, wash);
                p.fillRect(cell, glow);
                p.restore();
            }
            rounded({16, 17, 7, 7}, ink, 3.5);
            write({30, 9, 98, 22}, name, c.muted, 12, QFont::Medium);
            write({15, 30, 114, 31}, reading, c.text, 23, QFont::DemiBold);
            trend({16, 64, 112, 18}, m);
            break;
        case Capsules:
            panel(tilePanel(cell), ink);
            arc({15, 14, 18, 18}, m, 90, 350, 3);
            write({41, 0, w * .32, 46}, name, c.muted, 12);
            write({41 + w * .32, 0, w * .68 - 56, 46}, reading, c.text, 14, QFont::DemiBold, Qt::AlignRight);
            break;
        case Dial: {
            const QPointF hub(78, 77);
            const QRectF dial(30, 29, 96, 96);
            arc(dial, m, 190, 200, 6);
            for (int tick = 0; tick <= 40; ++tick)
            {
                p.save();
                p.translate(hub);
                p.rotate(-100 + tick * 5.);
                const bool mainTick = tick % 5 == 0;
                p.setPen(QPen(tick <= n * 40 ? ink
                              : mainTick     ? c.muted
                                             : c.rule,
                              mainTick ? 2. : 1., Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(0, -56), QPointF(0, mainTick ? -63 : -59));
                p.restore();
            }
            p.setPen(Qt::NoPen);
            if (n >= 0)
            {
                p.save();
                p.translate(hub);
                p.rotate(-100 + 200 * n);
                p.setBrush(ink);
                p.drawPolygon(QPolygonF{{-3, 0}, {0, -43}, {3, 0}});
                p.drawEllipse(QPointF(0, 0), 5, 5);
                p.setBrush(c.surface);
                p.drawEllipse(QPointF(0, 0), 2, 2);
                p.restore();
            }
            write({8, 89, 140, 26}, reading, c.text, 21, QFont::DemiBold, Qt::AlignCenter);
            write({4, 114, 148, 18}, name, c.muted, 12, QFont::Medium, Qt::AlignCenter);
            break;
        }
        case Ridges: {
            if (i >= g.columns)
                rounded({16, -g.gap * .5, w - 32., 1}, c.rule, 0);
            if (col)
                rounded({-g.gap * .5, 12, 1, h - 24.}, c.rule, 0);
            rounded({14, 17, 7, 7}, ink, 3.5);
            write({28, 8, 104, 24}, name, c.muted, 13, QFont::Medium);
            write({13, 30, 126, 34}, reading, c.text, 24, QFont::DemiBold);
            const QRectF plot(150, 13, 165, 47);
            p.setPen(QPen(c.rule, .9, Qt::DotLine));
            for (int k = 0; k <= 6; ++k)
            {
                double x = plot.left() + plot.width() * k / 6.;
                p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
            }
            rounded({plot.x(), plot.bottom(), plot.width(), 1}, c.rule, 0);
            trend(plot, m);
            if (n >= 0)
            {
                const QPointF here(plot.right(), plot.bottom() - plot.height() * n);
                auto glow = ink;
                glow.setAlpha(42);
                p.setPen(Qt::NoPen);
                p.setBrush(glow);
                p.drawEllipse(here, 7, 7);
                p.setBrush(ink);
                p.drawEllipse(here, 3.3, 3.3);
            }
            break;
        }
        case Matrix: {
            write({14, 6, 111, 21}, name, c.muted, 12, QFont::Medium);
            write({13, 24, 112, 32}, reading, c.text, 22, QFont::DemiBold);
            p.setPen(Qt::NoPen);
            for (int j = 0; j < 75; ++j)
            {
                int x = j / 5, y = 4 - j % 5;
                const double level = qBound(0., n * 75 - j, 1.);
                const auto color = mix(ink, c.text, x / 65.);
                const QPointF center(136 + x * 9, 14 + y * 9);
                p.setBrush(mix(c.rule, color, std::sqrt(level)));
                const double radius = 2.45 + level;
                p.drawEllipse(center, radius, radius);
            }
            break;
        }
        case Spectrum: {
            if (col)
                rounded({-g.gap * .5, 15, 1, 98}, c.rule, 0);
            rounded({15, 17, 12, 4}, ink, 2);
            write({35, 8, 113, 22}, name, c.muted, 12, QFont::Medium);
            write({14, 29, 133, 33}, reading, c.text, 24, QFont::DemiBold);
            for (int k = 0; k < 26; ++k)
                rounded({16. + k * 5, 110, 3.4, 3.4}, c.rule, 1.7);
            int last = 26;
            for (auto it = history.crbegin(); it != history.crend(); ++it)
            {
                const int k = 25 - qRound((history.last().time - it->time) * 25. / 30000.);
                if (k < 0 || k == last)
                    continue;
                last = k;
                const auto value = normalized(m, it->values[m]);
                if (value < 0)
                    continue;
                const double height = 3.4 + 42 * value;
                rounded({16. + k * 5, 113.4 - height, 3.4, height}, mix(ink, c.surface, .57 * (1. - k / 25.)), 1.7);
            }
            break;
        }
        case Layers:
        case Orbit:
            break;
        }
        p.restore();
    }
    if (g.footer)
    {
        double y = bounds.height() - 40;
        rounded({16, y, bounds.width() - 32, 1}, c.rule, 0);
        for (int i : {0, 1})
        {
            auto m = i == 0 ? Down : Up;
            write({bounds.width() * .5 * i + 5, y + 2, bounds.width() * .5 - 10, 34}, (i ? "↑  " : "↓  ") + value(m),
                  c.inks[m], 13, QFont::DemiBold, Qt::AlignCenter);
        }
    }
    p.restore();
}
} // namespace Monitor
