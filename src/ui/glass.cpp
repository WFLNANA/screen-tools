#include "glass.h"
#include <array>
#include <algorithm>

namespace PanelStyle
{
namespace
{
QColor alpha(QColor color, int value)
{
    color.setAlpha(value);
    return color;
}

QPixmap makeMist(bool night)
{
    // Much smaller than a window backing store. Smooth interpolation diffuses
    // the overlapping pools of colour even on a high-DPI display.
    QImage image(320, 208, QImage::Format_RGB32);
    image.fill(QColor(night ? "#102038" : "#e6f0fa"));
    QPainter p(&image);
    auto pool = [&](int x, int y, int radius, const char *day, const char *dark) {
        QColor ink(night ? dark : day);
        QRadialGradient g(x, y, radius);
        g.setColorAt(0, ink);
        g.setColorAt(.44, alpha(ink, 168));
        g.setColorAt(1, alpha(ink, 0));
        p.fillRect(image.rect(), g);
    };
    pool(10, 130, 146, "#95d4ff", "#11436a");
    pool(139, -26, 149, "#a4f2eb", "#115458");
    pool(252, 34, 92, "#fff2d8", "#493d3f");
    pool(302, 191, 162, "#a7c7fb", "#213b70");
    pool(137, 203, 97, "#c4f0fc", "#19455b");
    pool(40, 7, 95, "#e3ecff", "#273b61");
    p.end();
    return QPixmap::fromImage(std::move(image));
}

struct Hues
{
    QColor sky, body, edge;
};

Hues hues(Glyph g)
{
    switch (g)
    {
    case Glyph::Video: return {"#ffcb96", "#ff735c", "#c42a51"};
    case Glyph::EntireRecord: return {"#ffbdcc", "#f45b87", "#aa2552"};
    case Glyph::Pipette:
    case Glyph::Fullscreen: return {"#7df6e0", "#10b6be", "#00658a"};
    case Glyph::LongShot: return {"#ffdd93", "#ffa833", "#cb5b19"};
    case Glyph::Eye: return {"#a8f7d0", "#17b992", "#067572"};
    default: return {"#83e5ff", "#398dff", "#254fcf"};
    }
}

void slab(QPainter &p, QRectF box, qreal r, const Hues &c, bool glass)
{
    p.setPen(Qt::NoPen);
    for (int i = 5; i > 0; --i)
    {
        p.setBrush(alpha(c.edge, 5 + 3 * (5 - i)));
        p.drawRoundedRect(box.translated(-1, 6).adjusted(-i, -i, i, i), r + i, r + i);
    }
    QLinearGradient fill(box.topLeft(), box.bottomRight());
    fill.setColorAt(0, glass ? QColor(255, 255, 255, 207) : c.sky);
    fill.setColorAt(.48, glass ? alpha(c.sky, 165) : c.body);
    fill.setColorAt(1, glass ? alpha(c.body, 155) : c.edge);
    QLinearGradient rim(box.topLeft(), box.bottomLeft());
    rim.setColorAt(0, QColor(255, 255, 255, 248));
    rim.setColorAt(.65, QColor(255, 255, 255, 80));
    rim.setColorAt(1, QColor(255, 255, 255, 190));
    p.setPen(QPen(rim, 1.45));
    p.setBrush(fill);
    p.drawRoundedRect(box, r, r);
    p.setPen(QPen(QColor(255, 255, 255, 56), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(box.adjusted(2, 2, -2, -2), r - 2, r - 2);
}

void lens(QPainter &p, QPointF center, qreal r)
{
    p.save();
    p.translate(center);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(113, 18, 43, 62));
    p.drawEllipse(QPointF(0, 3), r + 4, r + 4);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(), r + 4, r + 4);
    QRadialGradient red(-r * .4, -r * .53, r * 1.6);
    red.setColorAt(0, QColor("#ffaf86"));
    red.setColorAt(.42, QColor("#ff5154"));
    red.setColorAt(1, QColor("#cf153f"));
    p.setBrush(red);
    p.drawEllipse(QPointF(), r, r);
    p.restore();
}

void drawInstrument(QPainter &p, Glyph glyph, const Hues &c)
{
    const QPen white(Qt::white, 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const bool video = glyph == Glyph::Video;
    if (glyph == Glyph::Screenshot || video)
    {
        p.save();
        p.rotate(-13);
        slab(p, {-55, -49, 115, 83}, 16, c, false);
        p.restore();
        p.rotate(6);
        slab(p, {-65, -31, 116, 80}, 15, c, true);
        p.translate(-7, 9);
        p.setPen(white);
        for (int i : {-1, 1})
            for (int j : {-1, 1})
                p.drawPolyline(QPolygonF{{25. * i, 25. * j}, {41. * i, 25. * j}, {41. * i, 12. * j}});
        if (video)
        {
            lens(p, {}, 13);
            return;
        }
        p.setPen(QPen(QColor(255,255,255,155), 1.5));
        p.drawLine(-6, 0, 6, 0);
        p.drawLine(0, -6, 0, 6);
        p.translate(24, 7);
        p.rotate(-15);
        QPolygonF pointer{{0, 0}, {37, 20}, {22, 23}, {30, 39}, {21, 43}, {13, 27}, {3, 38}};
        p.setBrush(alpha(c.edge, 88));
        p.setPen(Qt::NoPen);
        p.drawPolygon(pointer.translated(0, 4));
        QLinearGradient tip(0, 0, 26, 39);
        tip.setColorAt(0, Qt::white);
        tip.setColorAt(1, QColor("#dceeff"));
        p.setBrush(tip);
        p.setPen(QPen(c.edge, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolygon(pointer);
    }
    else if (glyph == Glyph::Pin)
    {
        p.save();
        p.rotate(-10);
        slab(p, {-33, -46, 99, 68}, 12, c, false);
        p.restore();
        p.rotate(4);
        slab(p, {-65, -23, 100, 68}, 12, c, true);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        for (int i = 0; i < 3; ++i)
            p.drawEllipse(QPointF(-54 + i * 8, -12), 2.4, 2.4);
        p.setBrush(alpha(Qt::white, 155));
        p.drawRoundedRect(QRectF(-58, -3, 86, 41), 6, 6);
        p.setBrush(c.edge);
        p.setPen(QPen(Qt::white, 2.5));
        p.drawEllipse(QPointF(29, -8), 23, 23);
        icon(glyph, false, Qt::white).paint(&p, QRect(14, -23, 30, 30));
    }
    else if (glyph == Glyph::Pipette)
    {
        p.translate(0, 34);
        p.rotate(-42);
        for (auto color : {Glyph::Video, Glyph::Screenshot, Glyph::Pipette})
        {
            slab(p, {-21, -88, 42, 104}, 10, hues(color), false);
            p.setPen(Qt::NoPen);
            p.setBrush(alpha(Qt::white, 65));
            p.drawRect(QRectF(-20, -59, 40, 25));
            p.setBrush(alpha(Qt::white, 223));
            p.drawRoundedRect(QRectF(-17, -16, 34, 28), 7, 7);
            p.setBrush(c.edge);
            p.drawEllipse(QPointF(0, -2), 4, 4);
            p.rotate(42);
        }
    }
    else if (glyph == Glyph::LongShot)
    {
        p.rotate(9);
        slab(p, {-29, -52, 69, 102}, 11, c, false);
        p.rotate(-14);
        slab(p, {-43, -42, 69, 101}, 11, c, true);
        p.setPen(white);
        for (int y : {-25, -14})
            p.drawLine(-28, y, 10, y);
        p.drawLine(-9, 1, -9, 39);
        p.drawPolyline(QPolygonF{{-22, 26}, {-9, 39}, {4, 26}});
    }
    else if (glyph == Glyph::Eye)
    {
        p.rotate(-20);
        for (int i = 0; i < 2; ++i)
        {
            p.rotate(i * 55);
            slab(p, {-27., -55., 54., 110.}, 27, c, i != 0);
        }
        p.setPen(white);
        p.drawLine(0, -34, 0, 40);
        p.drawLine(0, 6, 15, -9);
        p.drawLine(0, 20, -15, 5);
    }
    else
    {
        slab(p, {-10, 20, 20, 30}, 5, c, true);
        slab(p, {-34, 47, 68, 7}, 3, c, true);
        slab(p, {-66, -46, 132, 85}, 12, c, false);
        slab(p, {-59, -39, 118, 64}, 7, c, true);
        if (glyph == Glyph::EntireRecord)
            lens(p, {0, -7}, 14);
        else
        {
            p.setPen(white);
            for (int i : {-1, 1})
            {
                p.drawLine(19 * i, -7 - 16 * i, 2 * i, -7 - 16 * i);
                p.drawLine(19 * i, -7 - 16 * i, 19 * i, -7 - i);
            }
            p.drawLine(-18, 8, 18, -22);
        }
    }
}
} // namespace

const QPixmap &mist(bool dark)
{
    static std::array<QPixmap, 2> maps;
    auto &map = maps[dark];
    if (map.isNull())
        map = makeMist(dark);
    return map;
}

void paintGlassScene(QPainter &p, QRectF bounds, Glyph glyph, bool wide)
{
    const auto c = hues(glyph);
    const bool dark = darkTheme();
    p.save();
    p.translate(bounds.topLeft());
    const qreal w = bounds.width(), h = bounds.height();
    const QRectF box(0, 0, w, h);
    const bool tool = glyph == Glyph::Pin || glyph == Glyph::Pipette;
    const QPointF center = tool ? QPointF(w * .76, h * .49)
                          : !wide ? QPointF(w * .5, h * .333)
                          : h < 150 ? QPointF(w * .66, h * .48)
                                    : QPointF(w * .736, h * .435);
    const qreal size = std::min({w * (wide ? .0026 : .0048), h * (wide ? (h < 150 ? .0067 : .005) : .0044), wide ? 1.52 : 1.1});
    QLinearGradient base(0, h, w, 0);
    base.setColorAt(0, dark ? tokens().base : QColor("#f9fcff"));
    base.setColorAt(1, dark ? tokens().window : QColor("#e9f6ff"));
    p.fillRect(box, base);
    QLinearGradient wash(0, h, w, 0);
    wash.setColorAt(0, alpha(c.sky, dark ? 10 : 18));
    wash.setColorAt(1, alpha(c.body, dark ? 76 : 104));
    p.fillRect(box, wash);
    QRadialGradient glow(center, size * 124);
    glow.setColorAt(0, alpha(c.sky, dark ? 92 : 205));
    glow.setColorAt(1, alpha(c.sky, 0));
    p.fillRect(box, glow);
    // Fine refraction lines cross the lower edge of each glass instrument.
    p.save();
    p.scale(w, h);
    for (int i = 0; i < 3; ++i)
    {
        QPainterPath ribbon;
        ribbon.moveTo(-.04, .48 + i * .16);
        ribbon.cubicTo(.38, .21 + i * .18, .56, 1.1 - i * .19, 1.04, .32 - i * .10);
        ribbon.lineTo(1.04, 1.05);
        ribbon.lineTo(-.04, 1.05);
        ribbon.closeSubpath();
        QLinearGradient sheen(.31, .52, 1., 1.);
        sheen.setColorAt(0, alpha(Qt::white, dark ? 5 : 64));
        sheen.setColorAt(1, alpha(c.body, dark ? 12 : 24));
        p.setBrush(sheen);
        p.setPen(QPen(alpha(Qt::white, dark ? 34 : 136), 0));
        p.drawPath(ribbon);
    }
    p.restore();
    p.translate(center);
    p.scale(size, size);
    p.setPen(Qt::NoPen);
    p.setBrush(alpha(dark ? c.sky : c.edge, 60));
    for (int x = 0; x < 5; ++x)
        for (int y = 0; y < 4; ++y)
            p.drawEllipse(QPointF(54 + x * 7, -45 + y * 7), .9, .9);
    drawInstrument(p, glyph, c);
    p.restore();
}

void paintLaunchArrow(QPainter &p, QPointF center, bool hot)
{
    const auto &t = tokens();
    p.save();
    p.translate(center);
    p.setBrush(hot ? t.highlight : alpha(t.base, darkTheme() ? 160 : 199));
    p.setPen(QPen(alpha(Qt::white, darkTheme() ? 52 : 220), 1));
    p.drawEllipse(QPointF(), 16, 16);
    p.setPen(QPen(hot ? t.highlightedText : t.text, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(-5, 5, 5, -5);
    p.drawPolyline(QPolygonF{{-3, -5}, {5, -5}, {5, 3}});
    p.restore();
}
} // namespace PanelStyle
