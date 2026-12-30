#include "actionscene.h"
#include "glass.h"
#include <QImageReader>
#include <array>

namespace PanelStyle
{
namespace
{
// The panorama assets are 3x. Keep only the largest requested size of each until the panel hides.
std::array<QPixmap, 2> &landscapes()
{
    static std::array<QPixmap, 2> images;
    return images;
}
} // namespace

QPixmap landscape(bool night, QSizeF targetPixels)
{
    auto &image = landscapes()[night];
    const qreal scale = qMax(targetPixels.width() / landscapeSize.width(), targetPixels.height() / landscapeSize.height());
    const QSize size = landscapeSize * (qBound(1, qCeil(scale * 3), 3) / 3.);
    if (image.width() < size.width())
    {
        // Loading by filename through QPixmap would leave a second reference in Qt's pixmap cache.
        QImageReader reader(night ? ":/themes/jianshan-night.png" : ":/themes/jianshan-day.png");
        reader.setScaledSize(size);
        image = QPixmap::fromImage(reader.read());
    }
    return image;
}

void releaseLandscapes()
{
    landscapes() = {};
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
        p.setPen(tokens().keycapInk);
        p.drawText(box, Qt::AlignVCenter, fm.elidedText(shortcut, Qt::ElideMiddle, box.width()));
    }
    else
        for (auto &key : parts)
        {
            const QRect cap(box.left(), box.y(), fm.horizontalAdvance(key.trimmed()) + padding, box.height());
            p.setPen(tokens().keycapBorder);
            p.setBrush(tokens().keycapSurface);
            p.drawRoundedRect(cap, 5, 5);
            p.setPen(tokens().keycapInk);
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

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath mask;
        const int radius = tokens().radiusCard;
        mask.addRoundedRect(QRectF(rect()), radius, radius);
        p.setClipPath(mask);
        const bool compact = height() < 150;
        paintGlassScene(p, rect(), glyph, compact);
        p.setPen(QPen(tokens().surfaceBorder, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
        if (!isEnabled())
            p.fillRect(rect(), QColor(9, 22, 42, 142));
        else if (isDown() || underMouse())
            p.fillRect(rect(), isDown() ? QColor(9, 22, 42, 52) : QColor(255, 255, 255, 18));
        const QColor ink = tokens().text;
        p.setPen(ink);
        QFont f = font();
        f.setPixelSize(19);
        f.setBold(true);
        p.setFont(f);
        const int y = compact ? 19 : 146;
        p.drawText(QRect(20, y, width() - 40, 30), Qt::AlignVCenter, accessibleName());
        f.setPixelSize(13);
        f.setBold(false);
        p.setFont(f);
        const auto shortcut = property("shortcutLabel").toString();
        if (!shortcut.isEmpty() && !tool())
            paintShortcut(p, {20, y + 36, compact ? width() / 2 : width() - 65, 22}, shortcut);
        else
        {
            p.setPen(tokens().placeholder);
            const int available = qMax(0, (tool() ? width() * 55 / 100 - 20 : width() - 65));
            p.drawText(QRect(20, y + 29, available, 24), Qt::AlignVCenter,
                       p.fontMetrics().elidedText(shortcut.isEmpty() ? accessibleDescription() : shortcut,
                                                  Qt::ElideRight, available));
        }
        if (!tool() || width() >= 320)
            paintLaunchArrow(p, tool() ? QPointF(138, 36) : QPointF(width() - 36, compact ? 49 : 174), underMouse() && isEnabled());
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
        {
            p.setPen(QPen(tokens().link, 3));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect().adjusted(2, 2, -2, -2), radius - 2, radius - 2);
        }
    }

  public:
    // The global QPushButton style supplies a smaller minimum height on repolish.
    QSize sizeHint() const override { return {0, maximumHeight()}; }

    SceneButton(Glyph value, const QString &name, const QString &detail, const QString &shortcut) : glyph(value)
    {
        setAccessibleName(name);
        setAccessibleDescription(detail);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(tool() ? 108 : 222);
        setProperty("captureScene", !tool());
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
