#include "actionscene.h"

namespace PanelStyle
{
const QPixmap &landscape(bool night)
{
    static const QPixmap day(":/themes/jianshan-day.png"), dusk(":/themes/jianshan-night.png");
    return night ? dusk : day;
}

void paintFinder(QPainter &p, Glyph glyph, QPointF center, bool quick)
{
    p.save();
    p.translate(center);
    p.setPen(QPen(Qt::white, 2.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (quick && glyph == Glyph::Video)
    {
        for (int x : {-1, 1})
            for (int y : {-1, 1})
                p.drawPolyline(QPolygonF{{55. * x, 60. * y}, {76. * x, 60. * y}, {76. * x, 39. * y}});
    }
    else if (glyph == Glyph::Screenshot || glyph == Glyph::Video)
    {
        const int w = quick ? 76 : 59, h = quick ? 60 : 37;
        p.setPen(QPen(Qt::white, 1.75));
        p.drawRect(QRect(-w, -h, w * 2, h * 2));
        p.setBrush(Qt::white);
        p.setPen(Qt::NoPen);
        for (int x : {-w, w})
            for (int y : {-h, h})
                p.drawRoundedRect(QRectF(x - 3, y - 3, 6, 6), 1, 1);
        if (glyph == Glyph::Screenshot)
        {
            p.translate(w - 10, h - 10);
            p.setPen(QPen(QColor("#16304f"), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolygon(QPolygonF{{0, 0}, {24, 10}, {14, 14}, {10, 24}});
        }
    }
    else if (glyph == Glyph::LongShot)
    {
        p.drawRoundedRect(QRectF(-24, -38, 48, 76), 7, 7);
        p.drawLine(0, -14, 0, 15);
        p.drawPolyline(QPolygonF{{-10, 5}, {0, 15}, {10, 5}});
    }
    else
    {
        p.drawRoundedRect(QRectF(-45, -30, 90, 57), 6, 6);
        p.drawLine(0, 27, 0, 36);
        p.drawLine(-15, 36, 15, 36);
        if (glyph == Glyph::Fullscreen)
            icon(Glyph::Screenshot, false, Qt::white).paint(&p, QRect(-17, -18, 34, 34));
    }
    if (glyph == Glyph::Video || glyph == Glyph::EntireRecord)
    {
        p.setPen(QPen(Qt::white, quick ? 4 : 2.5));
        p.setBrush(QColor("#ff4b56"));
        const int r = quick ? 14 : 12;
        p.drawEllipse(QPoint(), r, r);
    }
    p.restore();
}

void paintShortcut(QPainter &p, QRect box, QString shortcut)
{
    p.save();
    QFont font = p.font();
    font.setPixelSize(12);
    font.setWeight(QFont::DemiBold);
    p.setFont(font);
    const QFontMetrics fm(font);
    const auto parts = shortcut.split('+', Qt::SkipEmptyParts);
    int textWidth = 0;
    for (auto &key : parts)
        textWidth += fm.horizontalAdvance(key.trimmed());
    const int count = int(parts.size());
    const int spare = box.width() - textWidth - 4 * (count - 1);
    const int padding = count ? qMin(14, spare / count) : 0;
    if (padding < 6 || shortcut.endsWith('+'))
    {
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignVCenter, fm.elidedText(shortcut, Qt::ElideMiddle, box.width()));
    }
    else
        for (auto &key : parts)
        {
            const QRect cap(box.left(), box.y(), fm.horizontalAdvance(key.trimmed()) + padding, box.height());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 44));
            p.drawRoundedRect(cap, 5, 5);
            p.setPen(Qt::white);
            p.drawText(cap, Qt::AlignCenter, key.trimmed());
            box.setLeft(cap.right() + 5);
        }
    p.restore();
}

namespace
{
class SceneButton final : public QPushButton
{
    Glyph glyph;
    bool tool() const
    {
        return glyph == Glyph::Pin || glyph == Glyph::Pipette;
    }

    void paintTool(QPainter &p)
    {
        const bool pin = glyph == Glyph::Pin;
        p.fillRect(rect(), darkTheme() ? tokens().midlight : QColor(pin ? "#dceaff" : "#dbf3f1"));
        p.save();
        p.translate(width() - 104, 54);
        p.setPen(Qt::NoPen);
        if (pin)
        {
            for (int j : {1, 0})
            {
                QRect box(j * 43 - 57, -14 - j * 19, 86, 56);
                p.setBrush(j ? QColor("#a6c4ff") : QColor("#4b86f4"));
                p.drawRoundedRect(box, 7, 7);
                p.setBrush(Qt::white);
                p.drawRoundedRect(box.adjusted(4, 13, -4, -4), 4, 4);
                for (int i = 0; i < 3; ++i)
                    p.drawEllipse(box.topLeft() + QPoint(8 + i * 6, 7), 2, 2);
            }
            p.setBrush(QColor("#245ee4"));
            p.drawEllipse(QPoint(22, -4), 16, 16);
            PanelStyle::icon(glyph, false, Qt::white).paint(&p, QRect(11, -15, 22, 22));
        }
        else
        {
            p.translate(12, 44);
            p.rotate(-51);
            for (QColor color : {QColor("#86d0bc"), QColor("#48bda8"), QColor("#0b8c89")})
            {
                p.setBrush(color);
                p.drawRoundedRect(QRect(-21, -76, 42, 86), 6, 6);
                p.setBrush(Qt::white);
                p.drawRoundedRect(QRect(-18, -18, 36, 25), 4, 4);
                p.setBrush(tokens().iconInk);
                p.drawEllipse(QPoint(0, -7), 3, 3);
                p.rotate(30);
            }
        }
        p.restore();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath mask;
        const int radius = tokens().radiusCard;
        mask.addRoundedRect(QRectF(rect()), radius, radius);
        p.setClipPath(mask);
        if (tool())
            paintTool(p);
        else
        {
            const bool video = glyph == Glyph::Video || glyph == Glyph::EntireRecord;
            // Each tile opens a window on the same panorama, including the gaps between tiles.
            const auto &image = landscape(video || darkTheme());
            const int start = glyph == Glyph::Fullscreen     ? 352
                              : glyph == Glyph::LongShot     ? 603
                              : glyph == Glyph::EntireRecord ? 427
                                                             : 0;
            const int span = video ? 415 : glyph == Glyph::Screenshot ? 340 : 239;
            const qreal unit = image.width() / 842.;
            p.drawPixmap(QRectF(rect()), image, QRectF(start * unit, 0, span * unit, image.height()));
            paintFinder(p, glyph, {width() / 2., 81});
        }
        if (!isEnabled())
            p.fillRect(rect(), QColor(9, 22, 42, 142));
        else if (isDown() || underMouse())
            p.fillRect(rect(), isDown() ? QColor(9, 22, 42, 52) : QColor(255, 255, 255, 18));
        const QColor ink = tool() ? tokens().text : QColor(Qt::white);
        p.setPen(ink);
        QFont f = font();
        f.setPixelSize(19);
        f.setBold(true);
        p.setFont(f);
        const int y = tool() ? 19 : 157;
        p.drawText(QRect(20, y, width() - 40, 30), Qt::AlignVCenter, accessibleName());
        f.setPixelSize(13);
        f.setBold(false);
        p.setFont(f);
        const auto shortcut = property("shortcutLabel").toString();
        if (!shortcut.isEmpty() && !tool())
            paintShortcut(p, {20, 188, width() - 65, 21}, shortcut);
        else
        {
            p.setPen(tool() ? tokens().iconInk : QColor("#d1e3f3"));
            const int available = qMax(0, width() - (tool() ? 190 : 65));
            p.drawText(QRect(20, y + 29, available, 24), Qt::AlignVCenter,
                       p.fontMetrics().elidedText(shortcut.isEmpty() ? accessibleDescription() : shortcut,
                                                  Qt::ElideRight, available));
        }
        if (!tool() || width() >= 320)
        {
            p.translate(tool() ? 126 : width() - 34, tool() ? 34 : 185);
            if (!tool())
            {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(255, 255, 255, 45));
                p.drawEllipse(QPoint(), 15, 15);
            }
            p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(-5, 5, 5, -5);
            p.drawPolyline(QPolygonF{{-3, -5}, {5, -5}, {5, 3}});
            p.resetTransform();
        }
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
        {
            p.setPen(QPen(tokens().link, 3));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect().adjusted(2, 2, -2, -2), radius - 2, radius - 2);
        }
    }

  public:
    SceneButton(Glyph value, const QString &name, const QString &detail, const QString &shortcut) : glyph(value)
    {
        setAccessibleName(name);
        setAccessibleDescription(detail);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setProperty("toolScene", tool());
        setCursor(Qt::PointingHandCursor);
        setProperty("shortcutLabel", shortcut);
    }
};
} // namespace

QPushButton *sceneButton(Glyph glyph, const QString &name, const QString &detail, const QString &shortcut)
{
    return new SceneButton(glyph, name, detail, shortcut);
}
} // namespace PanelStyle
