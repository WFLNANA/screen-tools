#include "panelstyle.h"
#include <windows.h>
namespace PanelStyle
{
bool darkTheme()
{
    return qApp->property("deskDarkTheme").toBool();
}
Theme theme()
{
    return Theme(qApp->property("deskTheme").toInt());
}
bool softGlow()
{
    return theme() == Theme::Jigui && qApp->property("deskSoftGlow").toBool();
}
QString themeKey(Theme theme)
{
    switch (theme)
    {
    case Theme::Qinglan: return QStringLiteral("qinglan");
    case Theme::Jigui: return QStringLiteral("jigui");
    default: return QStringLiteral("classic");
    }
}
Theme themeFromKey(const QString &key)
{
    if (key == QLatin1String("qinglan"))
        return Theme::Qinglan;
    if (key == QLatin1String("jigui"))
        return Theme::Jigui;
    return Theme::Classic;
}
void setThemeOpacity(int percent)
{
    qApp->setProperty("deskThemeOpacity", qBound(65, percent, 100));
}
void setTheme(bool dark, Theme theme, bool soft)
{
    installHoverMotion();
    dark = dark || theme == Theme::Jigui;
    qApp->setProperty("deskDarkTheme", dark);
    qApp->setProperty("deskTheme", int(theme));
    qApp->setProperty("deskSoftGlow", soft);
    QPalette pal = qApp->style()->standardPalette();
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        pal.setColor(role, dark ? QColor("#f2f2f2") : QColor("#20252b"));
    pal.setColor(QPalette::AlternateBase, dark ? QColor("#384455") : QColor("#edf2f9"));
    pal.setColor(QPalette::Midlight, dark ? QColor("#485976") : QColor("#dce9fa"));
    pal.setColor(QPalette::Base, dark ? QColor("#373737") : QColor(Qt::white));
    pal.setColor(QPalette::Button, dark ? QColor("#414141") : QColor(Qt::white));
    pal.setColor(QPalette::Window, dark ? QColor("#202020") : QColor("#f4f9fd"));
    pal.setColor(QPalette::Highlight, dark ? QColor("#486288") : QColor("#336ade"));
    pal.setColor(QPalette::Link, dark ? QColor("#a2c1ff") : QColor("#285cb3"));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::PlaceholderText, dark ? QColor("#c3c3c3") : QColor("#586570"));
    if (theme == Theme::Qinglan)
    {
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            pal.setColor(role, QColor(dark ? "#edf0ff" : "#151d3b"));
        pal.setColor(QPalette::PlaceholderText, QColor(dark ? "#b6c3e1" : "#4e5c7b"));
        pal.setColor(QPalette::Window, QColor(dark ? "#192038" : "#f2f6ff"));
        pal.setColor(QPalette::Base, QColor(dark ? "#28314d" : "#ffffff"));
        pal.setColor(QPalette::Button, pal.color(QPalette::Base));
        pal.setColor(QPalette::AlternateBase, QColor(dark ? "#26304e" : "#e9edfc"));
        pal.setColor(QPalette::Midlight, QColor(dark ? "#37316a" : "#eae8ff"));
        pal.setColor(QPalette::Link, QColor(dark ? "#c4b7ff" : "#5944c3"));
        pal.setColor(QPalette::Highlight, QColor(dark ? "#6948ca" : "#5944c3"));
    }
    if (theme == Theme::Jigui)
    {
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            pal.setColor(role, QColor("#eef4ff"));
        pal.setColor(QPalette::PlaceholderText, QColor("#a8b6d2"));
        pal.setColor(QPalette::Window, QColor("#0d1322"));
        pal.setColor(QPalette::Base, QColor(soft ? "#1b2739" : "#17253a"));
        pal.setColor(QPalette::Button, pal.color(QPalette::Base));
        pal.setColor(QPalette::AlternateBase, QColor(soft ? "#263449" : "#1a2c41"));
        pal.setColor(QPalette::Midlight, QColor(soft ? "#223844" : "#143644"));
        pal.setColor(QPalette::Link, QColor(soft ? "#9cd9e4" : "#73f4f1"));
        pal.setColor(QPalette::Highlight, pal.color(QPalette::Link));
        pal.setColor(QPalette::HighlightedText, QColor("#04141e"));
    }
    qApp->setPalette(pal);
    QApplication::setEffectEnabled(Qt::UI_AnimateCombo, false);
}
QIcon icon(Glyph g, bool tile, QColor lineColor, QColor background, const QImage &artwork)
{
    QPixmap image(128, 128);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(128. / iconTileSize, 128. / iconTileSize);
    QColor neonInk;
    if (tile && theme() == Theme::Jigui && !background.isValid() && artwork.isNull())
    {
        neonInk = qApp->palette().color(QPalette::Link);
        background = QColor("#132f44");
        if (g == Glyph::Video || g == Glyph::RegionRecord || g == Glyph::LongShot)
        {
            neonInk = QColor(softGlow() ? "#b9aacf" : "#c8b4ff");
            background = QColor("#28234a");
        }
        else if (g == Glyph::EntireRecord)
        {
            neonInk = QColor("#ff9ab9");
            background = QColor("#372536");
        }
        else if (g == Glyph::Eye)
        {
            neonInk = QColor("#78efcb");
            background = QColor("#143936");
        }
    }
    if (tile)
    {
        QLinearGradient tone(8, 0, 40, 48);
        if (g == Glyph::Eye)
        {
            tone.setColorAt(0, QColor("#54c39e"));
            tone.setColorAt(1, QColor("#19826e"));
        }
        else if (g == Glyph::Video || g == Glyph::RegionRecord || g == Glyph::EntireRecord)
        {
            tone.setColorAt(0, QColor("#9e87f4"));
            tone.setColorAt(1, QColor("#695ac2"));
        }
        else
        {
            tone.setColorAt(0, QColor("#66a4ff"));
            tone.setColorAt(1, QColor("#3563df"));
        }
        p.setBrush(background.isValid() ? QBrush(background) : QBrush(tone));
        QColor rim = neonInk;
        if (rim.isValid())
            rim.setAlpha(softGlow() ? 94 : 151);
        p.setPen(rim.isValid() ? QPen(rim, 1.2) : Qt::NoPen);
        const int radius = neonInk.isValid() ? 8 : iconTileRadius;
        p.drawRoundedRect(iconTileBounds, radius, radius);
        p.translate(5, 5);
        p.scale(38. / 48, 38. / 48);
    }
    if (!artwork.isNull())
    {
        const QRectF bounds(4, 4, 40, 40);
        const QSizeF size = QSizeF(artwork.size()).scaled(bounds.size(), Qt::KeepAspectRatio);
        const QRectF target(bounds.center() - QPointF(size.width() / 2, size.height() / 2), size);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(target, artwork);
        p.end();
        return QIcon(image);
    }
    const QColor ink = lineColor.isValid() ? lineColor : neonInk.isValid() ? neonInk : tile ? QColor(Qt::white)
        : theme() != Theme::Classic ? qApp->palette().color(QPalette::PlaceholderText) : QColor("#515b70");
    p.setPen(QPen(ink, tile ? 3.0 : 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    if (g == Glyph::Screenshot || g == Glyph::Fullscreen)
    {
        QPainterPath stroke;
        for (auto xy : QList<QPointF>{{9, 11}, {39, 11}, {9, 37}, {39, 37}})
        {
            double dx = xy.x() < 24 ? 8 : -8, dy = xy.y() < 24 ? 8 : -8;
            stroke.moveTo(xy + QPointF(dx, 0));
            stroke.lineTo(xy);
            stroke.lineTo(xy + QPointF(0, dy));
        }
        p.drawPath(stroke);
        if (g == Glyph::Fullscreen)
            p.drawRoundedRect(QRectF(15, 17, 18, 14), 2, 2);
        else
        {
            p.drawLine(17, 29, 28, 18);
            p.drawLine(29, 18, 29, 23);
            p.drawLine(24, 18, 29, 18);
        }
    }
    else if (g == Glyph::RegionRecord || g == Glyph::EntireRecord)
    {
        p.drawRoundedRect(QRectF(6, 10, 36, 26), 4, 4);
        p.drawLine(18, 40, 30, 40);
        if (g == Glyph::RegionRecord)
        {
            QPen pen = p.pen();
            pen.setStyle(Qt::DashLine);
            pen.setWidthF(1.6);
            p.setPen(pen);
            p.drawRect(QRectF(11, 15, 20, 14));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#c43d69"));
        p.drawEllipse(QPointF(35, 17), 3, 3);
    }
    else if (g == Glyph::LongShot)
    {
        p.drawRoundedRect(QRectF(11, 5, 26, 38), 3, 3);
        p.drawLine(24, 13, 24, 34);
        p.drawLine(19, 29, 24, 34);
        p.drawLine(24, 34, 29, 29);
    }
    else if (g == Glyph::Video)
    {
        p.drawRoundedRect(QRectF(6, 13, 25, 22), 4, 4);
        QPainterPath path;
        path.moveTo(31, 20);
        path.lineTo(41, 14);
        path.lineTo(41, 34);
        path.lineTo(31, 28);
        p.drawPath(path);
    }
    else if (g == Glyph::Eye)
    {
        QPainterPath path;
        path.moveTo(5, 24);
        path.cubicTo(15, 7, 33, 7, 43, 24);
        path.cubicTo(33, 41, 15, 41, 5, 24);
        p.drawPath(path);
        p.drawEllipse(QPointF(24, 24), 5.5, 5.5);
    }
    else if (g == Glyph::Toolbox)
    {
        for (int i = 0; i < 4; i++)
            p.drawRoundedRect(QRectF(8 + i % 2 * 18, 8 + i / 2 * 18, 13, 13), 3, 3);
    }
    else if (g == Glyph::Pin)
    {
        p.drawRoundedRect(QRectF(16, 7, 16, 6), 2, 2);
        QPainterPath pin;
        pin.moveTo(19, 13);
        pin.lineTo(19, 22);
        pin.lineTo(13, 27);
        pin.lineTo(13, 31);
        pin.lineTo(35, 31);
        pin.lineTo(35, 27);
        pin.lineTo(29, 22);
        pin.lineTo(29, 13);
        p.drawPath(pin);
        p.drawLine(24, 31, 24, 42);
    }
    else if (g == Glyph::Pipette)
    {
        p.drawLine(21, 12, 36, 27);
        QPainterPath pipette;
        pipette.moveTo(24, 15);
        pipette.lineTo(10, 29);
        pipette.lineTo(8, 40);
        pipette.lineTo(19, 38);
        pipette.lineTo(33, 24);
        pipette.moveTo(26, 17);
        pipette.lineTo(33, 10);
        pipette.cubicTo(39, 4, 45, 11, 40, 17);
        pipette.lineTo(33, 24);
        p.drawPath(pipette);
    }
    else if (g == Glyph::Folder)
    {
        QPainterPath path;
        path.moveTo(6, 16);
        path.lineTo(6, 12);
        path.lineTo(19, 12);
        path.lineTo(23, 16);
        path.lineTo(41, 16);
        path.lineTo(41, 36);
        path.lineTo(6, 36);
        path.closeSubpath();
        p.drawPath(path);
        p.drawLine(7, 20, 39, 20);
    }
    else if (g == Glyph::Pause)
    {
        p.drawLine(18, 11, 18, 37);
        p.drawLine(30, 11, 30, 37);
    }
    else if (g == Glyph::Stop)
    {
        p.drawRoundedRect(QRectF(12, 12, 24, 24), 3, 3);
    }
    else if (g == Glyph::Exit)
    {
        p.drawArc(QRectF(9, 9, 30, 30), 120 * 16, 300 * 16);
        p.drawLine(24, 5, 24, 23);
    }
    else if (g == Glyph::Device)
    {
        p.drawRoundedRect(QRectF(6, 8, 36, 26), 4, 4);
        p.drawLine(24, 35, 24, 40);
        p.drawLine(15, 40, 33, 40);
    }
    else if (g == Glyph::Network)
    {
        p.drawLine(16, 9, 16, 37);
        p.drawPolyline(QPolygonF{{9, 30}, {16, 37}, {23, 30}});
        p.drawLine(32, 39, 32, 11);
        p.drawPolyline(QPolygonF{{25, 18}, {32, 11}, {39, 18}});
    }
    else if (g == Glyph::Search)
    {
        p.drawEllipse(QRectF(8, 8, 24, 24));
        p.drawLine(29, 29, 40, 40);
    }
    else if (g == Glyph::Rename)
    {
        p.drawLine(8, 13, 28, 13);
        p.drawLine(8, 23, 22, 23);
        p.drawLine(8, 33, 16, 33);
        p.drawPolygon(QPolygonF{{21, 34}, {35, 20}, {41, 26}, {27, 40}, {19, 42}});
    }
    else if (g == Glyph::TextScan)
    {
        p.drawPolyline(QPolygonF{{7, 16}, {7, 8}, {15, 8}});
        p.drawPolyline(QPolygonF{{33, 8}, {41, 8}, {41, 16}});
        p.drawPolyline(QPolygonF{{41, 32}, {41, 40}, {33, 40}});
        p.drawPolyline(QPolygonF{{15, 40}, {7, 40}, {7, 32}});
        p.drawLine(16, 18, 32, 18);
        p.drawLine(16, 24, 32, 24);
        p.drawLine(16, 30, 27, 30);
    }
    else if (g == Glyph::Download)
    {
        p.drawLine(24, 8, 24, 30);
        p.drawPolyline(QPolygonF{{16, 22}, {24, 30}, {32, 22}});
        p.drawPolyline(QPolygonF{{9, 31}, {9, 39}, {39, 39}, {39, 31}});
    }
    else if (g == Glyph::Check)
    {
        p.drawPolyline(QPolygonF{{10, 25}, {20, 34}, {39, 15}});
    }
    else if (g == Glyph::Refresh)
    {
        p.drawArc(QRectF(9, 9, 30, 30), 35 * 16, 267 * 16);
        p.drawPolyline(QPolygonF{{39, 9}, {39, 18}, {30, 18}});
    }
    else if (g == Glyph::Activity)
    {
        p.drawRoundedRect(QRectF(5, 8, 38, 32), 5, 5);
        p.drawPolyline(QPolygonF{{10, 26}, {17, 26}, {21, 17}, {26, 31}, {30, 23}, {38, 23}});
    }
    else if (g == Glyph::Panel)
    {
        p.drawRoundedRect(QRectF(6, 10, 36, 28), 4, 4);
        p.drawLine(17, 11, 17, 37);
    }
    else if (g == Glyph::Settings)
    {
        p.drawEllipse(QPointF(24, 24), 12, 12);
        p.drawEllipse(QPointF(24, 24), 4, 4);
        p.translate(24, 24);
        for (int i = 0; i < 8; ++i)
        {
            p.drawLine(0, -13, 0, -16);
            p.rotate(45);
        }
    }
    else if (g == Glyph::Close)
    {
        p.drawLine(14, 14, 34, 34);
        p.drawLine(34, 14, 14, 34);
    }
    else if (g == Glyph::Minimize)
        p.drawLine(13, 28, 35, 28);
    else if (g == Glyph::Lock || g == Glyph::Unlock)
    {
        QPainterPath shackle;
        const qreal left = g == Glyph::Lock ? 16 : 20;
        shackle.moveTo(left, g == Glyph::Lock ? 22 : 16);
        shackle.arcTo(QRectF(left, 8, 16, 16), 180, -180);
        shackle.lineTo(left + 16, 22);
        p.drawPath(shackle);
        p.drawRoundedRect(QRectF(12, 22, 24, 16), 3, 3);
        p.drawLine(24, 28, 24, 32);
    }
    else if (g == Glyph::Previous || g == Glyph::Next)
    {
        const int direction = g == Glyph::Previous ? -1 : 1;
        p.drawPolyline(QPolygonF{{24. - direction * 4, 14}, {24. + direction * 5, 24},
                                 {24. - direction * 4, 34}});
    }
    else if (g == Glyph::Play)
    {
        QPainterPath path;
        path.moveTo(16, 9);
        path.lineTo(38, 24);
        path.lineTo(16, 39);
        path.closeSubpath();
        p.drawPath(path);
    }
    else if (g == Glyph::Info)
    {
        p.drawEllipse(QPointF(24, 24), 17, 17);
        p.drawPoint(24, 16);
        p.drawLine(24, 23, 24, 32);
    }
    else if (g == Glyph::Warning)
    {
        p.drawPolygon(QPolygonF{{24, 7}, {42, 39}, {6, 39}});
        p.drawLine(24, 18, 24, 27);
        p.drawPoint(24, 33);
    }
    else
    {
        p.drawEllipse(QPointF(24, 24), 13, 13);
        p.drawEllipse(QPointF(24, 24), 4, 4);
    }
    return QIcon(image);
}
// Only shade the silhouette. Text and live charts can paint directly at the display's resolution.
static void drawShadow(QPainter &p, QRectF box, qreal radius, int spread, int dy, int opacity)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath outside;
    outside.addRect(box.adjusted(-spread, -spread, spread, spread + dy));
    outside.addRoundedRect(box, radius, radius);
    p.setClipPath(outside, Qt::IntersectClip);
    p.setPen(Qt::NoPen);
    QColor ink = darkTheme() ? QColor(0, 5, 12) : QColor(31, 54, 80);
    for (int i = spread; i >= 1; --i)
    {
        ink.setAlpha(qRound(opacity * (spread + 1. - i) / spread));
        p.setBrush(ink);
        p.drawRoundedRect(box.translated(0, dy).adjusted(-i, -i, i, i), radius + i, radius + i);
    }
    p.restore();
}

void paintFloatingSurface(QPainter &painter, const QRectF &bounds, qreal radius)
{
    drawShadow(painter, bounds, radius, 6, 2, darkTheme() ? 19 : 12);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    auto surface = qApp->palette().color(QPalette::Base);
    surface.setAlpha(255);
    painter.setBrush(surface);
    painter.drawRoundedRect(bounds, radius, radius);
    painter.restore();
}

class CardShadow final : public QGraphicsEffect
{
    QWidget *card;
    QVariantAnimation hover;
    double level = 0.;

  public:
    explicit CardShadow(QWidget *w) : QGraphicsEffect(w), card(w)
    {
        hover.setEasingCurve(QEasingCurve::OutCubic);
        connect(&hover, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            level = v.toDouble();
            update();
        });
        w->installEventFilter(this);
    }
    QRectF boundingRectFor(const QRectF &rect) const override
    {
        return rect.marginsAdded(QMarginsF(cardShadowMargins));
    }
    bool eventFilter(QObject *, QEvent *event) override
    {
        const auto type = event->type();
        if (type != QEvent::Enter && type != QEvent::Leave && type != QEvent::Hide && type != QEvent::EnabledChange)
            return false;
        const double target = (type == QEvent::Enter || (type == QEvent::EnabledChange && card->underMouse())) && card->isEnabled() ? 1. : 0.;
        hover.stop();
        if (motionEnabled() && type != QEvent::Hide && level != target)
        {
            hover.setDuration(qMax(40, qRound(180 * qAbs(target - level))));
            hover.setStartValue(level);
            hover.setEndValue(target);
            hover.start();
        }
        else
        {
            level = target;
            update();
        }
        return false;
    }
    void draw(QPainter *p) override
    {
        const int alpha = theme() == Theme::Qinglan ? (darkTheme() ? 11 : 4) : (darkTheme() ? 16 : 7);
        drawShadow(*p, QRectF(card->rect()), 16, qRound(6 + level * 3), qRound(2 + level), qRound(alpha * (1 + level)));
        drawSource(p);
    }
};

QFrame *surfaceCard()
{
    auto *frame = new QFrame;
    frame->setObjectName("whiteCard");
    frame->setGraphicsEffect(new CardShadow(frame));
    return frame;
}

QFrame *toolBar()
{
    auto *frame = new QFrame;
    frame->setObjectName("deskToolBar");
    return frame;
}

class SectionTabs final : public QTabBar
{
  protected:
    void paintEvent(QPaintEvent *event) override
    {
        QTabBar::paintEvent(event);
        if (!hasFocus() || !window()->testAttribute(Qt::WA_KeyboardFocusChange) || currentIndex() < 0)
            return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Link));
        const auto tab = tabRect(currentIndex());
        painter.drawRoundedRect(QRectF(tab.center().x() - 8, tab.bottom() - 4, 16, 2), 1, 1);
    }
};

QTabBar *sectionTabs()
{
    auto *tabs = new SectionTabs;
    tabs->setProperty("sectionTabs", true);
    tabs->setExpanding(false);
    tabs->setDrawBase(false);
    tabs->setFocusPolicy(Qt::StrongFocus);
    return tabs;
}

class ActivityIndicator final : public QWidget
{
  public:
    ActivityIndicator()
    {
        setFixedSize(20, 20);
        timer.setInterval(50);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!motionEnabled())
            {
                timer.stop();
                return;
            }
            angle = (angle + 24) % 360;
            update();
        });
    }

  protected:
    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        if (motionEnabled())
            timer.start();
    }

    void hideEvent(QHideEvent *event) override
    {
        timer.stop();
        QWidget::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto ring = QRectF(rect()).adjusted(3, 3, -3, -3);
        auto ink = palette().color(QPalette::WindowText);
        ink.setAlpha(50);
        painter.setPen(QPen(ink, 2));
        painter.drawEllipse(ring);
        painter.setPen(QPen(palette().color(QPalette::Link), 2, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(ring, (90 - angle) * 16, 105 * 16);
    }

  private:
    QTimer timer;
    int angle = 0;
};

QWidget *activityIndicator()
{
    return new ActivityIndicator;
}

void styleDialog(QDialog &dialog)
{
    dialog.setStyleSheet(stylesheet());
}

void information(QWidget *parent, const QString &title, const QString &text, QMessageBox::Icon icon)
{
    QMessageBox box(icon, title, text, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    styleDialog(box);
    auto *close = box.addButton("确定", QMessageBox::AcceptRole);
    close->setObjectName("accent");
    box.setDefaultButton(close);
    box.setEscapeButton(close);
    box.exec();
}

bool confirm(QWidget *parent, const QString &title, const QString &text, const QString &action)
{
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    styleDialog(box);
    auto *accept = box.addButton(action, QMessageBox::AcceptRole);
    auto *cancel = box.addButton("取消", QMessageBox::RejectRole);
    accept->setObjectName("accent");
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    return box.clickedButton() == accept;
}
class RecordingAreaDiagram final : public QWidget
{
    bool full;

  public:
    explicit RecordingAreaDiagram(bool fullDesktop) : full(fullDesktop)
    {
        setMinimumHeight(54);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void paintEvent(QPaintEvent *) override
    {
        const bool dark = darkTheme();
        const qreal scale = qMin(1.3, qMin((width() - 8) / 190., (height() - 8) / 92.));
        if (scale <= 0)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(width() / 2., height() / 2.);
        p.scale(scale, scale);
        const QRectF screen(-90, -42, 180, 84);
        p.setPen(Qt::NoPen);
        p.setBrush(dark ? QColor("#404557") : QColor("#dbe2ef"));
        p.drawRoundedRect(screen, 5, 5);
        p.setBrush(dark ? QColor("#565d70") : QColor("#f6f8fc"));
        p.drawRoundedRect(QRectF(-76, -31, 113, 54), 4, 4);
        p.setBrush(dark ? QColor("#464d60") : QColor("#e4eaf3"));
        p.drawRoundedRect(QRectF(-69, -23, 16, 36), 2, 2);
        for (int i = 0; i < 3; ++i)
            p.drawRoundedRect(QRectF(-46, -20 + i * 10, i == 2 ? 34 : 66, 3), 1.5, 1.5);
        const QRectF selection = full ? screen : QRectF(-47, -21, 94, 45);
        const QColor accent = dark ? QColor("#b9a8ff") : QColor("#7964c6");
        QColor tint = accent;
        tint.setAlpha(32);
        p.setBrush(tint);
        p.setPen(QPen(accent, 1.4, full ? Qt::SolidLine : Qt::DashLine));
        p.drawRoundedRect(selection, full ? 5 : 2, full ? 5 : 2);
        p.setBrush(accent);
        p.setPen(Qt::NoPen);
        for (auto corner : {selection.topLeft(), selection.topRight(), selection.bottomLeft(), selection.bottomRight()})
            p.drawRoundedRect(QRectF(corner - QPointF(2.2, 2.2), QSizeF(4.4, 4.4)), 1, 1);
    }
};

class ToolCardIcon final : public QLabel
{
    const Glyph glyph;
    const int extent;

    void refresh()
    {
        setPixmap(icon(glyph, true).pixmap(QSize(extent, extent), devicePixelRatioF()));
    }

  protected:
    void changeEvent(QEvent *event) override
    {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::PaletteChange)
            refresh();
    }

    void paintEvent(QPaintEvent *event) override
    {
        if (theme() != Theme::Jigui || height() >= extent)
        {
            QLabel::paintEvent(event);
            return;
        }
        const QPixmap image = pixmap();
        const QSizeF size = image.deviceIndependentSize().scaled(contentsRect().size(), Qt::KeepAspectRatio);
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(QRectF(contentsRect().topLeft(), size), image, QRectF(image.rect()));
    }

  public:
    ToolCardIcon(Glyph glyph, int extent) : glyph(glyph), extent(extent) { refresh(); }
};

QPushButton *toolCard(Glyph glyph, const QString &name, const QString &detail, bool prominent, const QString &shortcut)
{
    auto *button = new QPushButton;
    button->setObjectName("toolCard");
    button->setGraphicsEffect(new CardShadow(button));
    button->setAccessibleName(name);
    button->setAccessibleDescription(detail);
    button->setCursor(Qt::PointingHandCursor);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    if (prominent)
        button->setProperty("tint", glyph == Glyph::Screenshot ? "blue" : "violet");
    auto *layout = new QVBoxLayout(button);
    layout->setContentsMargins(prominent ? 22 : 16, prominent ? 18 : 12, prominent ? 22 : 16, prominent ? 18 : 12);
    layout->setSpacing(9);
    auto *title = new QLabel(name);
    title->setObjectName(prominent ? "featureName" : "cardName");
    auto *caption = new QLabel(detail);
    caption->setObjectName("muted");
    auto *words = new QVBoxLayout;
    words->setSpacing(2);
    words->setAlignment(Qt::AlignVCenter);
    words->addWidget(title);
    words->addWidget(caption);
    auto *line = new QHBoxLayout;
    line->setSpacing(13);
    const bool diagram = prominent && (glyph == Glyph::RegionRecord || glyph == Glyph::EntireRecord);
    const int iconSize = prominent && !diagram ? 46 : 34;
    line->addWidget(new ToolCardIcon(glyph, iconSize), 0, Qt::AlignLeft);
    if (diagram)
    {
        layout->addWidget(new RecordingAreaDiagram(glyph == Glyph::EntireRecord), 1);
        line->addLayout(words, 1);
        layout->addLayout(line);
    }
    else if (prominent)
    {
        line->addStretch();
        if (!shortcut.isEmpty())
        {
            auto *key = new QLabel(shortcut);
            key->setObjectName("keycap");
            line->addWidget(key, 0, Qt::AlignTop);
        }
        layout->addLayout(line);
        layout->addStretch();
        layout->addLayout(words);
    }
    else
    {
        line->addLayout(words, 1);
        layout->addLayout(line);
    }
    for (auto *w : button->findChildren<QWidget *>())
        w->setAttribute(Qt::WA_TransparentForMouseEvents);
    return button;
}
class Switch final : public QCheckBox
{
  public:
    explicit Switch(const QString &name)
    {
        setAccessibleName(name);
        setFixedSize(40, 26);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

  protected:
    bool hitButton(const QPoint &pt) const override
    {
        return rect().contains(pt);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled())
            p.setOpacity(0.55);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? (theme() != Theme::Classic ? palette().color(QPalette::Highlight) : QColor("#3467de"))
                               : QColor("#8792a3"));
        p.drawRoundedRect(QRectF(3, 5, 34, 16), 8, 8);
        p.setBrush(isChecked() && theme() == Theme::Jigui ? palette().color(QPalette::HighlightedText) : QColor(Qt::white));
        p.drawEllipse(QPointF(isChecked() ? 28 : 12, 13), 6, 6);
    }
};
QCheckBox *toggle(const QString &name)
{
    return new Switch(name);
}
TitleBar::TitleBar(QWidget *parent, const std::function<void()> &lockScreen,
                   const std::function<void()> &openFolder) : QWidget(parent)
{
    setFixedHeight(36);
    auto *r = new QHBoxLayout(this);
    r->setContentsMargins(8, 0, 6, 0);
    r->setSpacing(2);
    r->addStretch();
    auto make = [&](Glyph g, const QString &name, const char *objectName) {
        auto *b = new QToolButton;
        b->setProperty("deskGlyph", int(g));
        b->setIconSize({18, 18});
        b->setAccessibleName(name);
        b->setObjectName(objectName);
        b->setFixedSize(34, 26);
        r->addWidget(b);
        return b;
    };
    if (openFolder)
    {
        auto *folder = make(Glyph::Folder, "打开保存目录", "folderShortcut");
        folder->setFocusPolicy(Qt::TabFocus);
        connect(folder, &QToolButton::clicked, this, openFolder);
    }
    if (lockScreen)
    {
        auto *lock = make(Glyph::Lock, "锁屏", "lockWindow");
        lock->setFocusPolicy(Qt::TabFocus);
        connect(lock, &QToolButton::clicked, this, lockScreen);
    }
    connect(make(Glyph::Minimize, "最小化", "windowControl"), &QToolButton::clicked, this,
            [this] { window()->showMinimized(); });
    connect(make(Glyph::Close, "关闭面板", "closeWindow"), &QToolButton::clicked, this, [this] { window()->close(); });
    refreshIcons();
}
void TitleBar::refreshIcons()
{
    const QColor ink = theme() != Theme::Classic ? qApp->palette().color(QPalette::PlaceholderText)
                                    : QColor(darkTheme() ? "#d1d1d1" : "#535d69");
    for (auto *button : findChildren<QToolButton *>(Qt::FindDirectChildrenOnly))
        button->setIcon(icon(Glyph(button->property("deskGlyph").toInt()), false, ink));
}
void TitleBar::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && window()->windowHandle())
        window()->windowHandle()->startSystemMove();
}
void FolderLabel::setPath(const QString &p)
{
    path = QDir::toNativeSeparators(p);
    setAccessibleDescription(path);
    setMinimumWidth(15);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    updatePath();
}
void FolderLabel::updatePath()
{
    setText(fontMetrics().elidedText(path, Qt::ElideMiddle, qMax(10, width() - 2)));
}
void FolderLabel::resizeEvent(QResizeEvent *e)
{
    QLabel::resizeEvent(e);
    updatePath();
}
class ChoiceDelegate final : public QStyledItemDelegate
{
    QComboBox *owner;

  public:
    explicit ChoiceDelegate(QComboBox *box) : QStyledItemDelegate(box), owner(box)
    {
    }
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &i) const override
    {
        auto size = QStyledItemDelegate::sizeHint(opt, i);
        return {size.width() + 54, qMax(40, size.height() + 14)};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        bool current = index.row() == owner->currentIndex();
        const bool active = opt.state.testFlag(QStyle::State_Selected) && owner->view()->window()->testAttribute(Qt::WA_KeyboardFocusChange);
        QRect r = opt.rect.adjusted(3, 1, -3, -1);
        if (active || current)
        {
            p->setPen(Qt::NoPen);
            p->setBrush(theme() != Theme::Classic ? owner->palette().color(active ? QPalette::Midlight : QPalette::AlternateBase)
                : darkTheme() ? QColor(active ? "#485976" : "#3f4959") : QColor(active ? "#e4efff" : "#f1f6ff"));
            p->drawRoundedRect(r, 8, 8);
        }
        QRect label = r.adjusted(11, 0, -29, 0);
        p->setFont(owner->font());
        p->setPen(current ? (theme() != Theme::Classic ? owner->palette().color(QPalette::Link)
                                          : QColor(darkTheme() ? "#ddeaff" : "#254c98"))
                          : owner->palette().color(QPalette::Text));
        p->drawText(label, Qt::AlignVCenter | Qt::AlignLeft,
                    opt.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, label.width()));
        if (current)
        {
            auto c = r.center();
            int x = r.right() - 17;
            p->setBrush(theme() != Theme::Classic ? owner->palette().color(QPalette::Highlight)
                                      : QColor(darkTheme() ? "#729cf0" : "#4a73c9"));
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPointF(x, c.y()), 8, 8);
            p->setPen(QPen(theme() == Theme::Jigui ? owner->palette().color(QPalette::HighlightedText) : QColor(Qt::white),
                           1.5, Qt::SolidLine, Qt::RoundCap,
                           Qt::RoundJoin));
            p->drawPolyline(QPolygonF{{double(x - 4), double(c.y())},
                                      {double(x - 1), double(c.y() + 3)},
                                      {double(x + 5), double(c.y() - 3)}});
        }
        p->restore();
    }
};
QScreen *controlScreen(const QWidget &trigger)
{
    if (auto *screen = QGuiApplication::screenAt(trigger.mapToGlobal(trigger.rect().center())))
        return screen;
    return trigger.screen();
}

QRect controlPopupBounds(const QWidget &anchor, QSize desired, const QScreen &screen)
{
    constexpr int gap = 3;
    const QRect work = screen.availableGeometry().adjusted(4, 4, -4, -4);
    const QRect field(anchor.mapToGlobal(QPoint()), anchor.size());
    const int below = work.bottom() - field.bottom() - gap;
    const int above = field.top() - work.top() - gap;
    const bool up = desired.height() > below && above > below;
    const QSize size(qBound(1, desired.width(), work.width()),
                     qBound(1, desired.height(), qMax(1, qMin(work.height(), up ? above : below))));
    const int y = up ? field.top() - gap - size.height() : field.bottom() + 1 + gap;
    return QRect(QPoint(qBound(work.left(), field.left(), work.right() + 1 - size.width()),
                        qBound(work.top(), y, work.bottom() + 1 - size.height())), size);
}

class ChoiceBox final : public QComboBox
{
    QRect openingBounds;
  public:
    ChoiceBox()
    {
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(36);
        setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        setStyleSheet("QComboBox { combobox-popup: 0; }");
        auto *list = new QListView;
        list->setProperty("deskMotionRows", true);
        list->setMouseTracking(true);
        list->setFrameStyle(QFrame::NoFrame);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setView(list);
        setItemDelegate(new ChoiceDelegate(this));
        setMaxVisibleItems(8);
        auto *popup = list->window();
        popup->setObjectName("choicePopup");
        roundWindow(*popup, 13);
        popup->setStyleSheet("QFrame#choicePopup{background:transparent;border:0;padding:12px;} "
                             "QListView{background:transparent;border:0;outline:0;}");
        list->viewport()->setAutoFillBackground(false);
        popup->installEventFilter(this);
    }

    void showPopup() override
    {
        int contentWidth = 160;
        for (int row = 0; row < count(); ++row)
            contentWidth = qMax(contentWidth, fontMetrics().horizontalAdvance(itemText(row)) + 72);
        if (!count())
            return;
        auto *popup = view()->window();
        auto *screen = controlScreen(*this);
        popup->setScreen(screen);
        popup->ensurePolished();
        const auto padding = popup->contentsMargins();
        int height = padding.top() + padding.bottom();
        for (int row = 0; row < qMin(count(), maxVisibleItems()); ++row)
            height += view()->sizeHintForRow(row);
        const QSize desired(qMax(width(), qMin(480, contentWidth)), height);
        QScopedValueRollback<QRect> placing(openingBounds, controlPopupBounds(*this, desired, *screen));
        popup->setMinimumWidth(openingBounds.width());
        QComboBox::showPopup();
    }

  protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        // Qt computes its own popup geometry in showPopup(). Correct its pending move/resize
        // before native mapping, keeping the built-in combo selection and keyboard handling.
        if (openingBounds.isValid() && object == view()->window() &&
            (event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::Show))
        {
            auto *popup = view()->window();
            if (popup->geometry() != openingBounds)
                popup->setGeometry(openingBounds);
        }
        return QComboBox::eventFilter(object, event);
    }

    void paintEvent(QPaintEvent *) override
    {
        const bool expanded = view()->isVisible();
        const bool transparent = property("deskTransparentControl").toBool();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool active = isEnabled() && (hasFocus() || expanded);
        if (!transparent || active)
        {
            QColor fill = palette().color(active ? QPalette::Midlight : QPalette::AlternateBase);
            if (transparent)
                fill.setAlpha(90);
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 9, 9);
        }
        auto inner = rect().adjusted(12, 0, -29, 0);
        const auto ink = palette().color(isEnabled() ? QPalette::Text : QPalette::PlaceholderText);
        p.setPen(ink);
        p.drawText(inner, Qt::AlignVCenter | Qt::AlignLeft,
                   fontMetrics().elidedText(currentText(), Qt::ElideMiddle, inner.width()));
        if (!transparent)
        {
            p.setBrush(theme() != Theme::Classic ? palette().color(QPalette::Base) : QColor(darkTheme() ? "#465366" : "#ffffff"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(width()-28, height()/2.-10, 22, 20), 6, 6);
        }
        p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        double x = width() - 16, y = height() / 2., v = expanded ? -1 : 1;
        p.drawPolyline(QPolygonF{{x - 4, y - v * 2}, {x, y + v * 2}, {x + 4, y - v * 2}});
    }
};
QComboBox *choiceBox()
{
    return new ChoiceBox;
}
// Paint straight into the per-pixel alpha surface. A one-bit window region would staircase the arc.
class RoundedSurface final : public QObject
{
    int radius;

  public:
    RoundedSurface(QWidget &w, int value) : QObject(&w), radius(value)
    {
        w.installEventFilter(this);
    }
    bool eventFilter(QObject *watched, QEvent *e) override
    {
        if (e->type() != QEvent::Paint)
            return false;
        auto *w = static_cast<QWidget *>(watched);
        bool menu = qobject_cast<QMenu *>(w);
        QPainter p(w);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(w->rect(), Qt::transparent);
        p.setRenderHint(QPainter::Antialiasing);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        const bool panel = w->objectName() == "panel";
        const bool control = w->objectName() == "choicePopup" || w->objectName() == "timePopup" ||
                             w->objectName() == "updatePopup";
        const int margin = panel ? panelShadowMargin : (menu || control) ? 8 : 0;
        const QRectF box = QRectF(w->rect()).adjusted(margin, margin, -margin, -margin);
        const bool qinglan = theme() == Theme::Qinglan;
        const bool jigui = theme() == Theme::Jigui;
        const int shapeRadius = (qinglan || jigui) && panel ? (jigui ? 17 : 24) : radius;
        if (margin)
            drawShadow(p, box, shapeRadius, control ? 4 : margin - 3, control ? 2 : 3, darkTheme() ? 18 : 12);
        const QColor tint = (qinglan || jigui) ? qApp->palette().color(QPalette::Window)
            : darkTheme() ? QColor(30, 37, 47) : QColor(243, 249, 253);
        QColor top = tint.lighter(darkTheme() ? 113 : 101), bottom = tint;
        top.setAlpha(panel ? 240 : 249);
        bottom.setAlpha(panel ? 235 : 249);
        if ((qinglan || jigui) && panel)
        {
            const QVariant opacity = qApp->property("deskThemeOpacity");
            const qreal alpha = (opacity.isValid() ? opacity.toInt() : jigui ? 88 : 84) / 100.;
            top = QColor(jigui ? "#111c30" : darkTheme() ? "#252d50" : "#f8faff");
            bottom = QColor(jigui ? "#0d1322" : darkTheme() ? "#191f37" : "#e2eaff");
            top.setAlphaF(alpha);
            bottom.setAlphaF(alpha);
        }
        QLinearGradient surface(box.topLeft(), box.bottomRight());
        surface.setColorAt(0, top);
        surface.setColorAt(1, bottom);
        const QColor rim(jigui ? "#435c7b" : darkTheme() ? "#68749a" : "#fdfdff");
        p.setPen((qinglan || jigui) && panel ? QPen(rim) : Qt::NoPen);
        p.setBrush(surface);
        p.drawRoundedRect(box, shapeRadius, shapeRadius);
        if (jigui && panel)
        {
            const QPointF start = box.topLeft() + QPointF(shapeRadius + 6, 0);
            const QPointF end = start + QPointF(70, 0);
            QLinearGradient neon(start, end);
            neon.setColorAt(0, qApp->palette().color(QPalette::Link));
            neon.setColorAt(1, Qt::transparent);
            p.setPen(QPen(neon, 1.4));
            p.drawLine(start, end);
        }
        return false;
    }
};
void roundWindow(QWidget &widget, int radius)
{
    if (widget.windowType() == Qt::Popup)
        widget.setWindowFlag(Qt::NoDropShadowWindowHint);
    widget.setWindowFlag(Qt::FramelessWindowHint);
    widget.setAttribute(Qt::WA_TranslucentBackground);
    widget.setAutoFillBackground(false);
    new RoundedSurface(widget, radius);
}
void enablePanelResize(QWidget &widget)
{
    if (QGuiApplication::platformName() != "windows")
        return;
    // Let Windows handle the resize loop while the widget draws its own frame.
    const auto hwnd = reinterpret_cast<HWND>(widget.winId());
    SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_THICKFRAME);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                                               SWP_NOACTIVATE);
}

bool panelResizeEvent(QWidget &widget, void *message, qintptr *result)
{
    const auto *event = static_cast<const MSG *>(message);
    if (event->message == WM_NCCALCSIZE)
    {
        *result = 0;
        return true;
    }
    if (event->message != WM_NCHITTEST || !widget.isVisible() || widget.isMaximized() || widget.isFullScreen())
        return false;

    POINT hit{static_cast<short>(LOWORD(event->lParam)), static_cast<short>(HIWORD(event->lParam))};
    ScreenToClient(event->hwnd, &hit);
    RECT client{};
    GetClientRect(event->hwnd, &client);
    const qreal scale = widget.devicePixelRatioF();
    const QPointF pos(hit.x / scale, hit.y / scale);
    constexpr int inset = panelShadowMargin;
    const QRectF face = QRectF(0, 0, client.right / scale, client.bottom / scale)
                            .adjusted(inset, inset, -inset, -inset);
    if (!face.adjusted(-4, -4, 4, 4).contains(pos))
    {
        *result = HTTRANSPARENT;
        return true;
    }
    constexpr int grip = 8;
    constexpr int corner = 24;
    const qreal left = pos.x() - face.left(), right = face.right() - pos.x();
    const qreal top = pos.y() - face.top(), bottom = face.bottom() - pos.y();
    if (left < grip)
        *result = top < corner ? HTTOPLEFT : bottom < corner ? HTBOTTOMLEFT : HTLEFT;
    else if (right < grip)
        *result = top < corner ? HTTOPRIGHT : bottom < corner ? HTBOTTOMRIGHT : HTRIGHT;
    else if (top < grip)
        *result = left < corner ? HTTOPLEFT : right < corner ? HTTOPRIGHT : HTTOP;
    else if (bottom < grip)
        *result = left < corner ? HTBOTTOMLEFT : right < corner ? HTBOTTOMRIGHT : HTBOTTOM;
    else
        *result = HTCLIENT;
    return true;
}

void styleMenu(QMenu &menu)
{
    if (!menu.property("smoothCorners").toBool())
    {
        menu.setWindowFlag(Qt::NoDropShadowWindowHint);
        roundWindow(menu, 10);
        menu.setProperty("smoothCorners", true);
        menu.setProperty("deskHoverDelegated", true);
    }
    menu.setSeparatorsCollapsible(true);
    menu.setMinimumWidth(248);
    const bool dark = darkTheme();
    menu.setStyleSheet(QStringLiteral(R"(
        QMenu{background:transparent;color:palette(text);border:0;padding:14px 14px;font-size:13px;}
        QMenu::item{padding:9px 16px 9px 29px;border:0;border-radius:6px;}
        QMenu#trayMenu::item{padding-left:10px;}
        QMenu::item:selected:enabled{color:%1;background:%2;}
        QMenu::item:disabled{color:%3;}
        QMenu::separator{height:1px;background:%4;margin:5px 7px;}
        QMenu::icon{padding-left:7px;}
        QMenu#trayMenu::icon{left:6px;}
    )").arg(theme() != Theme::Classic ? "palette(link)" : dark ? "#e9f1ff" : "#214d9b",
             theme() != Theme::Classic ? "palette(midlight)" : dark ? "#344963" : "#e1edfc",
             dark ? "#8491a3" : "#7a8797", dark ? "#465365" : "#dce5ef"));
}
QString fieldStylesheet()
{
    return QStringLiteral(R"(
QLineEdit,QPlainTextEdit,QAbstractSpinBox,QKeySequenceEdit{background:palette(alternate-base);color:palette(text);border:0;outline:0;border-radius:9px;padding:6px 10px;font-size:13px;}
QLineEdit:focus,QPlainTextEdit:focus,QAbstractSpinBox:focus,QKeySequenceEdit:focus{background:palette(midlight);}
QLineEdit:disabled,QPlainTextEdit:disabled,QAbstractSpinBox:disabled,QKeySequenceEdit:disabled{color:palette(placeholder-text);}
QAbstractSpinBox QLineEdit,QAbstractSpinBox QLineEdit:focus,QKeySequenceEdit QLineEdit,QKeySequenceEdit QLineEdit:focus{background:transparent;padding:0;}
QPlainTextEdit#ocrResult{font-size:15px;}
)");
}

static QString themeStylesheet(bool dark, bool jigui)
{
    QString style = QStringLiteral(R"(
QDialog{background:palette(window);}
QLabel{color:palette(text);}
QLabel#muted,QLabel#pathLabel,QLabel#metricDetail{color:palette(placeholder-text);}
QFrame#sidebar{border-right:1px solid %1;}
QLabel#keycap{color:palette(placeholder-text);background:palette(base);border:1px solid %1;}
QPushButton{background:palette(alternate-base);color:palette(text);}
QPushButton:enabled:hover,QPushButton:enabled:pressed,QPushButton:checked{background:palette(midlight);}
QPushButton:disabled{color:palette(placeholder-text);background:transparent;}
QPushButton#accent:enabled{color:white;background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #5866d8,stop:1 #6b46d6);}
QPushButton#accent:enabled:pressed{background:#4935a4;}
QPushButton#navItem{color:palette(placeholder-text);}
QPushButton#navItem:enabled:hover:!checked:!pressed{background:palette(alternate-base);}
QPushButton#navItem:checked,QPushButton#navItem:pressed{background:palette(midlight);color:palette(link);}
QPushButton#toolCard,QFrame#whiteCard,QFrame#pluginItem{border:1px solid %1;background:%2;}
QPushButton#toolCard{min-height:64px;}
QPushButton#toolCard[tint]{min-height:106px;}
QPushButton#toolCard[tint="blue"]{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 %3,stop:1 %2);}
QPushButton#toolCard[tint="violet"]{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 %4,stop:1 %2);}
QPushButton#toolCard:enabled:hover,QPushButton#toolCard:enabled:pressed{border-color:palette(link);}
QPushButton#toolCard:enabled:pressed{background:palette(midlight);}
QPushButton#pluginCardTarget{background:transparent;}
QFrame#pluginDrawer{background:palette(window);border-color:%1;}
QFrame#updateDivider,QFrame#pluginDivider,QFrame#deskToolBarDivider{background:%1;}
QFrame#updateStatusPanel,QPushButton#updateBanner{background:palette(alternate-base);border-color:%1;}
QLabel#updateStatus,QLabel#updatePercent,QLabel#updateBannerText{color:palette(text);}
QLabel#updateBannerAction,QPushButton#pluginDetail:enabled{color:palette(link);}
QPushButton#pluginDetail:enabled:hover,QPushButton#pluginDetail:enabled:pressed,
QToolButton#pluginIcon:hover,QToolButton#pluginIcon:pressed,
QPushButton#updateBanner:hover,QPushButton#updateBanner:pressed{background:palette(midlight);}
QProgressBar#updateProgress,QSlider::groove:horizontal{background:%5;}
QProgressBar#updateProgress::chunk,QSlider::sub-page:horizontal{background:palette(highlight);}
QSlider::handle:horizontal{border-color:palette(highlight);}
QToolButton#level:checked{background:palette(midlight);color:palette(link);}
QToolButton#level{color:palette(placeholder-text);}
QScrollBar:vertical{background:transparent;} QScrollBar::handle:vertical{background:%5;}
QFrame#deskToolBar{background:palette(base);border-color:%1;}
QFrame#deskToolBar QToolButton:hover,QFrame#deskToolBar QToolButton:pressed,
QFrame#deskToolBar QPushButton[toolBarAction=true]:hover,QFrame#deskToolBar QPushButton[toolBarAction=true]:pressed{background:palette(midlight);}
QTabBar[sectionTabs="true"]::tab{color:palette(placeholder-text);}
QTabBar[sectionTabs="true"]::tab:selected{color:palette(link);background:palette(midlight);}
QTabBar[sectionTabs="true"]::tab:hover{background:palette(midlight);}
QTableWidget#dnsResults,QTableWidget#pluginResults{color:palette(text);selection-color:palette(text);selection-background-color:palette(midlight);}
QTableWidget#dnsResults::item:selected,QTableWidget#pluginResults::item:selected{background:palette(midlight);}
QTableWidget#dnsResults::item:focus,QTableWidget#pluginResults::item:focus{border-color:palette(link);}
QTableWidget#dnsResults QHeaderView::section,QTableWidget#pluginResults QHeaderView::section{color:palette(placeholder-text);}
QLabel#themeHeading{font-size:32px;font-weight:700;}
)").arg(jigui ? "#314764" : dark ? "#4b567d" : "#fdfdff",
        jigui ? "rgba(18,27,44,242)" : dark ? "rgba(40,49,78,231)" : "rgba(255,255,255,222)",
        jigui ? "#152c42" : dark ? "#28385c" : "#e6eeff",
        jigui ? "#25213e" : dark ? "#37305d" : "#eee8ff",
        jigui ? "#59728e" : dark ? "#596893" : "#a3b1d1");
    if (jigui)
        style += QStringLiteral(R"(
QFrame#sidebar{background:rgba(19,28,45,190);}
QPushButton#toolCard,QFrame#whiteCard,QFrame#pluginItem,QFrame#pluginDrawer{border-radius:10px;}
QPushButton#navItem{border:1px solid transparent;border-radius:7px;}
QPushButton#navItem:checked{border-color:#416c81;border-left:2px solid palette(link);padding-left:11px;}
QPushButton#accent:enabled{color:palette(highlighted-text);background:palette(highlight);border-radius:7px;}
QPushButton#accent:enabled:hover{background:#a7f6f7;}
QPushButton#accent:enabled:pressed{background:#75b6c8;}
QLabel#keycap{font-family:Consolas;border-radius:5px;}
QLabel#themeHeading{font-size:35px;}
QSlider::handle:horizontal{background:palette(highlight);}
QPushButton#toolCard:focus{border-color:palette(link);}
)");
    return style;
}

QString stylesheet()
{
    QString style = QStringLiteral(R"(
QWidget#panel{color:#f4f4f4;background:transparent;border:0;}
QFrame#sidebar,QFrame#panelBody{background:transparent;border:0;} QDialog{background:#242424;}
QLabel{background:transparent;color:#f4f4f4;}
QLabel#appTitle{font-size:14px;font-weight:600;}
QLabel#section,QLabel#cardName,QLabel#ocrStatus{font-size:15px;font-weight:600;} QLabel#featureName{font-size:20px;font-weight:650;}
QLabel#muted,QLabel#pathLabel{font-size:13px;color:#c3c3c3;} QLabel#keycap{font-family:"Segoe UI";font-size:11px;color:#dadada;background:#444444;border-radius:8px;padding:3px 8px;}
QLabel#metricValue{font-family:"Segoe UI";font-size:34px;font-weight:700;}
QLabel#speedValue{font-family:"Segoe UI";font-size:17px;font-weight:600;}
QLabel#metricDetail{font-size:12px;color:#bdc9d7;}
QPushButton,QToolButton,QCheckBox,QRadioButton{border:0;outline:0;}
QPushButton{background:rgba(80,94,115,126);color:#f6f6f6;border-radius:9px;padding:6px 12px;min-height:19px;font-size:13px;}
QToolButton{background:transparent;border-radius:7px;}
QPushButton:pressed{background:#3b4658;}
QPushButton:disabled{color:#aeb8c5;background:rgba(64,74,90,100);}
QPushButton#accent:enabled{background:#3c68d8;color:white;} QPushButton:checked{background:#34486c;color:white;}
QPushButton#accent:enabled:pressed{background:#3156b5;}
QToolButton#pluginIcon{border-radius:12px;}
QToolButton#pluginIcon:hover{background:#3b4658;}
QToolButton#pluginIcon:pressed{background:#465676;}
QLineEdit#pluginSearch,QPushButton#pluginReload{padding:6px 12px;min-height:26px;max-height:26px;}
QPushButton#pluginCardTarget{background:transparent;border-radius:16px;padding:0;}
QPushButton#pluginCardTarget:enabled:pressed{background:rgba(148,185,255,26);}
QPushButton#pluginDetail{padding:4px 8px;min-height:28px;max-height:28px;}
QPushButton#pluginDetail:enabled{color:palette(link);}
QPushButton#pluginDetail:enabled:hover{background:#3e516b;}
QPushButton#pluginDetail:enabled:pressed{background:#465c79;}
QFrame#pluginDrawer{background:#252b35;border:1px solid #46566c;border-radius:14px;}
QFrame#pluginDrawer QPushButton{min-height:28px;}
QFrame#updateStatusPanel,QPushButton#updateBanner{background:#293543;border-radius:10px;}
QFrame#updateStatusPanel{border:1px solid #3b4b61;}
QLabel#updateStatus,QLabel#updatePercent,QLabel#updateBannerText{font-size:13px;color:#d6e4f5;}
QLabel#updateBannerAction{font-size:13px;font-weight:600;color:#a2c1ff;}
QPushButton#updateBanner:hover{background:#344358;}
QPushButton#updateBanner:pressed{background:#394d68;}
QLabel#updateWarning{background:#46392e;color:#f3ce9d;border:1px solid #655141;border-radius:10px;padding:8px 12px;font-size:13px;}
QFrame#updateDivider,QFrame#pluginDivider{background:#495565;border:0;}
QPushButton[updateAction="true"]{min-height:30px;}
QProgressBar#updateProgress{background:#40516a;border:0;border-radius:3px;}
QProgressBar#updateProgress::chunk{background:#a2c1ff;border-radius:3px;}
QPushButton#pluginDrawerScrim,QPushButton#pluginDrawerScrim:hover,QPushButton#pluginDrawerScrim:pressed{background:rgba(19,23,31,110);border:0;border-radius:12px;}
QPushButton[destructive="true"]{color:#ffd7d2;}
QPushButton#toolCard{padding:0;border:0;background:rgba(57,68,84,154);border-radius:16px;min-height:70px;}
QPushButton#toolCard[tint]{min-height:140px;}
QPushButton#toolCard[tint="blue"]{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 rgba(45,71,111,162),stop:1 rgba(57,68,84,144));}
QPushButton#toolCard[tint="violet"]{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 rgba(73,60,101,162),stop:1 rgba(57,68,84,144));}
QPushButton#toolCard:pressed{background:#344761;}
QToolButton#folderShortcut,QToolButton#lockWindow,QToolButton#windowControl,QToolButton#closeWindow{border-radius:6px;}
QToolButton#folderShortcut:pressed,QToolButton#lockWindow:pressed,QToolButton#windowControl:pressed{background:#3d5272;}
QToolButton#closeWindow:pressed{background:#593645;}
QFrame#whiteCard,QFrame#pluginItem{background:rgba(57,68,84,154);border:0;border-radius:16px;}
QToolButton#level{color:#dddddd;background:palette(alternate-base);border-radius:7px;padding:4px 0;font-size:12px;} QToolButton#level:checked{background:#364867;color:white;font-weight:700;}
QScrollArea{border:0;background:transparent;} QScrollBar:vertical{width:8px;background:#282828;} QScrollBar::handle:vertical{min-height:24px;background:#666666;border-radius:4px;} QScrollBar::sub-line:vertical,QScrollBar::add-line:vertical{height:0;} QScrollBar::sub-page:vertical,QScrollBar::add-page:vertical{background:transparent;}
QSlider::groove:horizontal{height:4px;background:#555;border-radius:2px;} QSlider::sub-page:horizontal{background:#81a5ef;} QSlider::handle:horizontal{background:white;border:2px solid #83a9f0;width:11px;margin:-5px 0;border-radius:7px;}
)");
    style += fieldStylesheet();
    if (!darkTheme())
        style += QStringLiteral(R"(
QDialog{background:#f4f9fd;}
QLabel{color:#20252b;} QLabel#muted,QLabel#pathLabel{color:#586570;} QLabel#metricDetail{color:#5c6b7a;} QLabel#keycap{color:#4b5866;background:#ecf1f6;}
QPushButton{background:rgba(216,230,245,148);color:#303943;} QPushButton:pressed{background:#dbe8f8;}
QPushButton:checked{background:#e1edff;color:#244f9c;} QPushButton:disabled{background:rgba(219,228,239,100);color:#737f8d;}
QPushButton#accent:enabled{background:#30353b;color:white;}
QPushButton#accent:enabled:pressed{background:#252a30;}
QToolButton#pluginIcon:hover{background:#e1edff;}
QToolButton#pluginIcon:pressed{background:#cddffb;}
QPushButton#pluginDetail:enabled:hover{background:#deebfa;}
QPushButton#pluginDetail:enabled:pressed{background:#cfdef3;}
QPushButton#pluginCardTarget:enabled:pressed{background:rgba(72,122,193,20);}
QToolButton#folderShortcut:pressed,QToolButton#lockWindow:pressed,QToolButton#windowControl:pressed{background:#c6dbf5;}
QToolButton#closeWindow:pressed{background:#f4cbd3;}
QFrame#pluginDrawer{background:#f6faff;border-color:#cfdae8;}
QFrame#updateStatusPanel,QPushButton#updateBanner{background:#edf3fa;}
QFrame#updateStatusPanel{border-color:#d6e1ef;}
QLabel#updateStatus,QLabel#updatePercent,QLabel#updateBannerText{color:#344c67;}
QLabel#updateBannerAction{color:#285cb3;}
QPushButton#updateBanner:hover{background:#e3edfb;}
QPushButton#updateBanner:pressed{background:#d7e5f8;}
QLabel#updateWarning{background:#fff4e4;color:#7b4717;border-color:#eed6b2;}
QFrame#updateDivider,QFrame#pluginDivider{background:#dbe4ee;}
QProgressBar#updateProgress{background:#d6e2f0;}
QProgressBar#updateProgress::chunk{background:#336ade;}
QPushButton#pluginDrawerScrim,QPushButton#pluginDrawerScrim:hover,QPushButton#pluginDrawerScrim:pressed{background:rgba(33,54,81,62);border:0;}
QPushButton[destructive="true"]{color:#9c3027;}
QPushButton#toolCard,QFrame#whiteCard,QFrame#pluginItem{background:rgba(255,255,255,136);border:0;}
QPushButton#toolCard[tint="blue"]{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 rgba(211,229,255,160),stop:1 rgba(255,255,255,138));}
QPushButton#toolCard[tint="violet"]{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 rgba(229,221,251,160),stop:1 rgba(255,255,255,138));}
QPushButton#toolCard:pressed{background:#e4eefb;}

QToolButton#level{color:#435163;} QToolButton#level:checked{color:#234f9b;background:#e4eeff;}
QScrollBar:vertical{background:transparent;} QScrollBar::handle:vertical{background:#bdc9d4;}
)");
    style += QStringLiteral("QDialog#longShotPanel{background:transparent;border:0;}");
    const bool dark = darkTheme();
    style += QStringLiteral(R"(
QFrame#deskToolBar { background:%1; border:1px solid %2; border-radius:10px; }
QFrame#deskToolBarDivider { background:%2; }
QFrame#deskToolBar QToolButton,QFrame#deskToolBar QPushButton[toolBarAction=true] {
    background:transparent; color:palette(text); border-radius:7px;
}
QFrame#deskToolBar QToolButton:hover,QFrame#deskToolBar QPushButton[toolBarAction=true]:hover { background:%3; }
QFrame#deskToolBar QToolButton:pressed,QFrame#deskToolBar QPushButton[toolBarAction=true]:pressed { background:%4; }
QFrame#deskToolBar[deskTransparentControl=true] { background:transparent; border-color:transparent; }
QFrame#deskToolBar[deskTransparentControl=true] QToolButton,
QFrame#deskToolBar[deskTransparentControl=true] QPushButton[toolBarAction=true] { background:transparent; }
QFrame#deskToolBar[deskTransparentControl=true] QToolButton:hover,
QFrame#deskToolBar[deskTransparentControl=true] QPushButton[toolBarAction=true]:hover { background:%5; }
)").arg(dark ? "#222c3b" : "#f9fbfe", dark ? "#46566e" : "#c4d2e4", dark ? "#344359" : "#e7eef9",
         dark ? "#374e70" : "#dce9ff", dark ? "rgba(175,201,255,38)" : "rgba(84,127,192,32)");
    style += QStringLiteral(R"(
QPushButton#navItem{background:transparent;color:%1;border:0;border-radius:10px;min-height:44px;padding:0 12px;text-align:left;font-size:13px;}
QPushButton#navItem:enabled:hover:!checked:!pressed{background:%2;}
QPushButton#navItem:checked{background:%3;color:palette(link);font-weight:600;}
QPushButton#navItem:pressed{background:%4;}
)").arg(dark ? "#c3cfdd" : "#536374", dark ? "#29394c" : "#eaf1f9", dark ? "#344963" : "#e1edfc",
         dark ? "#3d5677" : "#cfdef3");
    style += QStringLiteral(R"(
QTabBar[sectionTabs="true"]::tab{background:transparent;color:%1;padding:7px 12px;border:0;outline:0;border-radius:7px;}
QTabBar[sectionTabs="true"]::tab:selected{color:%2;background:%4;font-weight:600;}
QTabBar[sectionTabs="true"]::tab:hover{background:%4;}
QTableWidget#dnsResults,QTableWidget#pluginResults{background:transparent;border:0;color:%2;selection-color:%2;selection-background-color:%4;font-size:13px;}
QTableWidget#dnsResults::item,QTableWidget#pluginResults::item{padding:2px 6px;border:1px solid transparent;}
QTableWidget#dnsResults::item:selected,QTableWidget#pluginResults::item:selected{background:%4;}
QTableWidget#dnsResults::item:focus,QTableWidget#pluginResults::item:focus{border:1px solid %3;}
QTableWidget#dnsResults QHeaderView,QTableWidget#pluginResults QHeaderView{background:transparent;}
QTableWidget#dnsResults QHeaderView::section,QTableWidget#pluginResults QHeaderView::section{background:transparent;color:%1;border:0;padding:4px 6px;font-size:12px;font-weight:600;}
)")
                 .arg(dark ? "#c3cfdd" : "#536374", dark ? "#f2f5fa" : "#202a35",
                      dark ? "#a2c1ff" : "#285cb3", dark ? "#364b67" : "#deebfc");
    if (theme() != Theme::Classic)
        style += themeStylesheet(dark, theme() == Theme::Jigui);
    return style;
}
} // namespace PanelStyle
