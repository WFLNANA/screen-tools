#include "actionscene.h"

namespace PanelStyle
{
namespace
{
struct Landscape
{
    QColor sky, horizon, hills, shore;
};

Landscape landscape(Glyph glyph)
{
    switch (glyph)
    {
    case Glyph::Fullscreen: return {"#3daebc", "#b6f2da", "#289d98", "#114560"};
    case Glyph::LongShot: return {"#9872df", "#ffddda", "#956cd7", "#392a82"};
    case Glyph::Video: return {"#ed778b", "#ffd697", "#ce5168", "#542450"};
    case Glyph::EntireRecord: return {"#6966db", "#ffbfca", "#7858c9", "#281f65"};
    default: return {"#447bfc", "#a9e1ff", "#3773ed", "#162e88"};
    }
}

// Draw in a 110-unit-high strip. Only the landscape stretches with the window.
void scenery(QPainter &p, Glyph glyph, qreal width)
{
    const auto colors = landscape(glyph);
    const bool reversed = glyph == Glyph::Fullscreen || glyph == Glyph::EntireRecord || glyph == Glyph::Pin;
    p.save();
    if (reversed)
    {
        p.translate(width, 0);
        p.scale(-1, 1);
    }
    p.setPen(Qt::NoPen);
    QLinearGradient sky(0, 0, 0, 80);
    sky.setColorAt(0, colors.sky);
    sky.setColorAt(1, colors.horizon);
    p.fillRect(QRectF(0, 0, width, 110), sky);
    const bool night = glyph == Glyph::LongShot || glyph == Glyph::EntireRecord;
    const QPointF sun(width * .77, night ? 26 : 35);
    QRadialGradient glow(sun, 55);
    glow.setColorAt(0, QColor(255, 246, 206, 140));
    glow.setColorAt(1, QColor(255, 235, 194, 0));
    p.setBrush(glow);
    p.drawEllipse(sun, 55, 55);
    p.setBrush(QColor("#fff5d4"));
    if (night)
    {
        QPainterPath moon;
        moon.addEllipse(sun, 12, 12);
        QPainterPath shade;
        shade.addEllipse(sun + QPointF(5, -4), 11, 11);
        p.drawPath(moon.subtracted(shade));
        for (int n = 1; n <= 32; ++n)
        {
            const qreal x = width * ((n * 79) % 113) / 113.;
            const qreal y = 4 + (n * 19) % 41;
            const qreal r = n % 3 == 0 ? 1.1 : .65;
            if (qAbs(x - width / 2) > 49 && qAbs(x - sun.x()) > 13)
                p.drawEllipse(QPointF(x, y), r, r);
        }
    }
    else
        p.drawEllipse(sun, 12, 12);

    p.save();
    p.scale(width / 280, 1);
    auto ridge = [&](QPolygonF points, QColor color) {
        points << QPointF(280, 110) << QPointF(0, 110);
        p.setBrush(color);
        p.drawPolygon(points);
    };
    QColor distant = colors.hills;
    distant.setAlpha(100);
    ridge({{0,36},{20,40},{55,23},{68,31},{74,30},{116,51},{140,44},{174,56},
           {194,50},{213,57},{255,38},{280,44}}, distant);
    distant.setAlpha(175);
    ridge({{0,27},{23,38},{33,39},{76,61},{111,50},{125,57},{139,55},{185,69},
           {241,50},{252,52},{280,37}}, distant);
    ridge({{0,53},{46,61},{65,59},{111,68},{159,72},{189,77},{231,69},{280,61}}, colors.hills);

    if (glyph == Glyph::Fullscreen)
    {
        // Rolling grassland and wind turbines at a distance.
        p.setPen(QPen(QColor(239, 255, 248, 222), 1.7, Qt::SolidLine, Qt::RoundCap));
        for (const QPointF hub : {QPointF(34, 44), QPointF(66, 60)})
        {
            p.save();
            p.translate(hub);
            p.drawLine(0, 0, 0, 37);
            p.rotate(hub.x());
            for (int n = 0; n < 3; ++n)
            {
                p.drawLine(0, 0, 0, -17);
                p.rotate(120);
            }
            p.restore();
        }
        p.setPen(Qt::NoPen);
        for (int i : {0, 1})
        {
            QPainterPath hill;
            hill.moveTo(0, i ? 104 : 68);
            if (i)
                hill.cubicTo(110, 108, 165, 65, 280, 58);
            else
                hill.cubicTo(125, 75, 151, 116, 280, 84);
            hill.lineTo(280, 110);
            hill.lineTo(0, 110);
            QLinearGradient field(0, 0, 280, 0);
            field.setColorAt(0, i ? colors.hills : QColor("#87dcb2"));
            field.setColorAt(1, i ? colors.shore : colors.hills);
            p.fillPath(hill, field);
        }
        p.restore();
        p.restore();
        return;
    }
    QLinearGradient lake(0, 75, 0, 110);
    lake.setColorAt(0, colors.horizon);
    lake.setColorAt(1, colors.hills);
    p.fillRect(QRectF(0, 75, 280, 35), lake);
    p.setPen(QPen(QColor(255, 250, 221, 180), 1, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 9; ++i)
        p.drawLine(205 + (i * 7) % 10, 77 + i * 3, 227 - (i * 3) % 13, 77 + i * 3);
    p.setPen(Qt::NoPen);
    if (glyph == Glyph::Video || glyph == Glyph::EntireRecord)
    {
        // A skyline along the water, with reflected light below the quay.
        p.restore();
        for (int i = 0; i < 36; ++i)
        {
            const qreal x = width * i / 36.;
            const int h = 7 + (i * 29 % 13) + (i < 11 ? 14 : i > 28 ? 10 : 0);
            const qreal w = width / 36. + .5;
            p.fillRect(QRectF(x, 77 - h, w, h), colors.shore);
            p.fillRect(QRectF(x, 77, w, h * .8), QColor(30, 16, 77, 55));
            for (int k = 4; k < h; k += 5)
                if ((k + i) % 3)
                    p.fillRect(QRectF(x + w * .28, 77 - k, w * .38, 1.5), QColor(255, 231, 156, 180));
        }
        p.restore();
        return;
    }
    ridge({{0,50},{20,61},{59,73},{80,82},{139,87},{67,90},{114,97},{172,103},
           {204,110},{280,110}}, colors.shore);
    ridge({{0,110},{170,110},{212,102},{245,97},{231,93},{197,91},{244,81},{280,67}}, colors.shore);
    p.restore();

    // Staggered silhouettes frame the active area without covering the symbol.
    p.setBrush(colors.shore);
    for (int edge : {0, 1})
        for (int i = 0; i < 13; ++i)
        {
            const qreal x = edge ? width - i * 4 : i * 4;
            const qreal y = (edge ? 72 : 55) + i * (edge ? 1.5 : 2.);
            const qreal h = (11 + ((i * 17 + edge) % 19)) * (1 - i / 19.);
            for (int j = 0; j < 3; ++j)
            {
                const qreal base = y - j * h * .22;
                const qreal span = h * (.21 - j * .04);
                p.drawPolygon(QPolygonF{{x - span, base}, {x, base - h * .55}, {x + span, base}});
            }
        }
    p.restore();
}

void toolboxScene(QPainter &p, Glyph glyph, qreal span)
{
    const bool pin = glyph == Glyph::Pin;
    QLinearGradient tint(0, 0, span, 110);
    tint.setColorAt(0, QColor(pin ? "#2654bd" : "#7444c0"));
    tint.setColorAt(1, QColor(pin ? "#70c9fb" : "#fa8590"));
    p.fillRect(QRectF(0, 0, span, 110), tint);
    p.save();
    p.translate(span / 2, 55);
    p.setPen(Qt::NoPen);
    if (pin)
    {
        for (int i : {-2, -1, 1, 2})
        {
            p.setBrush(QColor(225, 250, 255, 65));
            p.drawRoundedRect(QRectF(i * 76 - 58, qAbs(i) * 13 - 33, 116, 76), 9, 9);
        }
        p.setBrush(QColor(33, 80, 181, 200));
        p.setPen(QPen(QColor(255, 255, 255, 215), 2.5));
        p.drawRoundedRect(QRectF(-59, -40, 118, 80), 8, 8);
        p.setBrush(Qt::white);
        for (int i : {0, 1, 2})
            p.drawEllipse(QPointF(-47 + i * 8, -29), 1.2, 1.2);
    }
    else
    {
        p.rotate(-18);
        const QColor swatches[] = {"#504bdb", "#45b8e5", "#40c9ac", "#ffd36c", "#fe8658", "#cf377c"};
        int i = -3;
        for (auto color : swatches)
        {
            p.setBrush(color);
            p.drawRoundedRect(QRectF(i * 45, 18 + qAbs(i) * 7, 43, 170), 7, 7);
            ++i;
        }
    }
    p.restore();
}

void viewfinder(QPainter &p, Glyph glyph)
{
    p.setPen(QPen(Qt::white, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(QColor(18, 29, 78, 36));
    if (glyph == Glyph::Screenshot || glyph == Glyph::Video)
    {
        p.drawRoundedRect(QRectF(-43, -27, 86, 54), 4, 4);
        p.setBrush(Qt::white);
        p.setPen(Qt::NoPen);
        for (int x : {-43, 43})
            for (int y : {-27, 27})
                p.drawRoundedRect(QRectF(x - 3.5, y - 3.5, 7, 7), 1, 1);
        if (glyph == Glyph::Screenshot)
        {
            p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(-7, 0, 7, 0);
            p.drawLine(0, -7, 0, 7);
            p.setPen(QPen(QColor("#17347c"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolygon(QPolygonF{{34,16},{56,26},{46,29},{41,39}});
        }
    }
    else if (glyph == Glyph::Fullscreen || glyph == Glyph::EntireRecord)
    {
        p.drawRoundedRect(QRectF(-42, -29, 84, 50), 5, 5);
        p.drawLine(0, 21, 0, 29);
        p.drawLine(-15, 29, 15, 29);
        if (glyph == Glyph::Fullscreen)
        {
            p.translate(0, -4);
            for (int i = 0; i < 4; ++i)
            {
                p.drawPolyline(QPolygonF{{5,-12},{12,-12},{12,-5}});
                p.drawLine(4, -4, 12, -12);
                p.rotate(90);
            }
        }
    }
    else if (glyph == Glyph::LongShot)
    {
        p.drawRoundedRect(QRectF(-22, -34, 44, 68), 5, 5);
        for (int y : {-21, 21})
            p.drawLine(-21, y, 21, y);
        p.drawLine(0, -11, 0, 11);
        p.drawPolyline(QPolygonF{{-8,4},{0,12},{8,4}});
    }
    else
    {
        icon(glyph, false, Qt::white).paint(&p, QRect(-38, -38, 76, 76));
    }
    if (glyph == Glyph::Video || glyph == Glyph::EntireRecord)
    {
        p.setPen(QPen(Qt::white, 3));
        p.setBrush(QColor("#ff4053"));
        p.drawEllipse(QPointF(0, glyph == Glyph::Video ? 0 : -4), 10, 10);
    }
}

class ActionScene final : public QWidget
{
    Glyph glyph;

  public:
    explicit ActionScene(Glyph value) : glyph(value)
    {
        setFixedHeight(value == Glyph::Pin || value == Glyph::Pipette ? 82 : 116);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath top;
        const int radius = tokens().radiusCard;
        top.addRoundedRect(QRectF(0, 0, width(), height() + radius), radius, radius);
        p.setClipPath(top);
        const qreal scale = height() / 110.;
        p.scale(scale, scale);
        const qreal span = width() / scale;
        if (glyph == Glyph::Pin || glyph == Glyph::Pipette)
            toolboxScene(p, glyph, span);
        else
            scenery(p, glyph, span);
        if (darkTheme() || !isEnabled())
            p.fillRect(QRectF(0, 0, span, 110), QColor(12, 18, 50, isEnabled() ? 58 : 145));
        p.translate(span / 2, 55);
        viewfinder(p, glyph);
    }
};
}

QWidget *actionScene(Glyph glyph)
{
    return new ActionScene(glyph);
}
}
