#include "panelstyle.h"
namespace PanelStyle
{
QIcon icon(Glyph g, bool tile)
{
    QPixmap image(128, 128);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(128. / 48, 128. / 48);
    if (tile)
    {
        QLinearGradient fill(0, 0, 40, 48);
        if (g == Glyph::Eye)
        {
            fill.setColorAt(0, QColor("#65d9c8"));
            fill.setColorAt(1, QColor("#21aaa9"));
        }
        else
        {
            fill.setColorAt(0, QColor(g == Glyph::Fullscreen ? "#51b8ff" : "#3cd1ff"));
            fill.setColorAt(1, QColor(g == Glyph::Fullscreen ? "#397df7" : "#0ba5f4"));
        }
        p.setBrush(fill);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(1, 1, 46, 46), 12, 12);
        p.translate(5, 5);
        p.scale(38. / 48, 38. / 48);
    }
    QColor ink = tile ? QColor(Qt::white) : QColor("#4a5572");
    p.setPen(QPen(ink, tile ? 3.0 : 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const QRectF square(9, 10, 30, 27);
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
    else if (g == Glyph::Close)
    {
        p.drawLine(14, 14, 34, 34);
        p.drawLine(34, 14, 14, 34);
    }
    else if (g == Glyph::Minimize)
        p.drawLine(13, 28, 35, 28);
    else if (g == Glyph::Play)
    {
        QPainterPath path;
        path.moveTo(16, 9);
        path.lineTo(38, 24);
        path.lineTo(16, 39);
        path.closeSubpath();
        p.drawPath(path);
    }
    else
    {
        p.drawEllipse(QPointF(24, 24), 13, 13);
        p.drawEllipse(QPointF(24, 24), 4, 4);
    }
    return QIcon(image);
}
QPushButton *toolCard(Glyph glyph, const QString &name, const QString &detail)
{
    auto *b = new QPushButton;
    b->setObjectName("toolCard");
    b->setCursor(Qt::PointingHandCursor);
    b->setAccessibleName(name);
    b->setAccessibleDescription(detail);
    b->setMinimumHeight(78);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *layout = new QHBoxLayout(b);
    layout->setContentsMargins(15, 12, 12, 12);
    layout->setSpacing(12);
    auto *symbol = new QLabel;
    symbol->setPixmap(icon(glyph, true).pixmap(42, 42));
    layout->addWidget(symbol);
    auto *col = new QVBoxLayout;
    col->setSpacing(3);
    col->setContentsMargins(0, 0, 0, 0);
    auto *label = new QLabel(name);
    label->setObjectName("cardName");
    auto *caption = new QLabel(detail);
    caption->setObjectName("muted");
    col->addStretch();
    col->addWidget(label);
    col->addWidget(caption);
    col->addStretch();
    layout->addLayout(col, 1);
    for (auto *item : b->findChildren<QWidget *>())
        item->setAttribute(Qt::WA_TransparentForMouseEvents);
    return b;
}
class Switch final : public QCheckBox
{
  public:
    explicit Switch(const QString &name)
    {
        setAccessibleName(name);
        setToolTip(name);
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
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? QColor("#519aff") : QColor("#c2c6ce"));
        p.drawRoundedRect(QRectF(3, 5, 34, 16), 8, 8);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(isChecked() ? 28 : 12, 13), 6, 6);
        if (hasFocus())
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor("#2469de"), 1));
            p.drawRoundedRect(QRectF(1, 2, 38, 22), 10, 10);
        }
    }
};
QCheckBox *toggle(const QString &name)
{
    return new Switch(name);
}
TitleBar::TitleBar(QWidget *parent) : QWidget(parent)
{
    setFixedHeight(36);
    auto *r = new QHBoxLayout(this);
    r->setContentsMargins(8, 0, 6, 0);
    r->setSpacing(2);
    r->addStretch();
    auto make = [&](Glyph g, QString name) {
        auto *b = new QToolButton;
        b->setIcon(icon(g));
        b->setIconSize({18, 18});
        b->setToolTip(name);
        b->setAccessibleName(name);
        b->setObjectName(g == Glyph::Close ? "closeWindow" : "windowControl");
        b->setFixedSize(34, 26);
        r->addWidget(b);
        return b;
    };
    connect(make(Glyph::Minimize, "最小化"), &QToolButton::clicked, this, [this] { window()->showMinimized(); });
    connect(make(Glyph::Close, "关闭面板"), &QToolButton::clicked, this, [this] { window()->close(); });
}
void TitleBar::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && window()->windowHandle())
        window()->windowHandle()->startSystemMove();
}
void FolderLabel::setPath(const QString &p)
{
    path = QDir::toNativeSeparators(p);
    setToolTip(path);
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
QString stylesheet()
{
    return QStringLiteral(R"(
QWidget#panel {color:#202534; background:#ffffff; border:1px solid #d9e0ed;border-radius:12px;}
QFrame#sidebar {background:#f3f7ff;border-radius:11px;} QFrame#panelBody {background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #f4f9ff,stop:0.55 #fbfcff,stop:1 white); border-radius:11px;}
QLabel {background:transparent;color:#202534;} QLabel#brand{font-size:16px;font-weight:700;} QLabel#heading{font-size:25px;font-weight:700;} QLabel#section{font-size:15px;font-weight:600;} QLabel#cardName{font-size:15px;font-weight:600;} QLabel#muted,QLabel#pathLabel{color:#667083;font-size:12px;}
QPushButton{color:#30394b;font-size:13px;background:#fff;border:1px solid #dce2ec;border-radius:6px;padding:6px 13px;min-height:18px;} QPushButton:hover{background:#f2f7ff;border-color:#b5cbf1;} QPushButton:focus,QToolButton:focus{border:1px solid #3b82f6;} QPushButton:disabled{color:#9ba4b1;background:#f3f5f8;border-color:#e5e8ee;}
QPushButton#accent{background:#377df5;color:white;border-color:#377df5;} QPushButton#accent:hover{background:#2569db;}
QPushButton#toolCard{min-height:78px;background:#fff;border:1px solid #e1e6ef;border-radius:11px;padding:0;} QPushButton#toolCard:hover,QPushButton#toolCard:focus{background:#f8fbff;border-color:#82b4ff;} QPushButton#toolCard:pressed{background:#eaf3ff;}
QToolButton#navItem{color:#485367;text-align:left;border:1px solid transparent;border-radius:8px;padding:8px;font-size:14px;} QToolButton#navItem:checked{color:#165aca;background:#dfebff;font-weight:600;} QToolButton#navItem:hover{background:#e9f0fc;} QToolButton#navItem:focus{border-color:#7aaaf5;}
QToolButton#windowControl,QToolButton#closeWindow{background:transparent;border:1px solid transparent;border-radius:4px;} QToolButton#windowControl:hover{background:#e3eaf6;} QToolButton#closeWindow:hover{background:#fadce2;}
QPushButton#link{background:transparent;color:#286ac7;border:1px solid transparent;padding:3px 5px;} QPushButton#link:hover{background:#edf4ff;} QFrame#whiteCard{background:white;border:1px solid #e0e5ed;border-radius:13px;}
QLabel#notice{color:#315282;background:#eaf2ff;border-radius:5px;padding:6px 10px;font-size:12px;} QComboBox,QTimeEdit{color:#30394b;background:#fff;border:1px solid #d9e0ea;border-radius:5px;padding:4px 6px;}
QToolButton#level{border:1px solid transparent;border-radius:4px;background:transparent;color:#777f8c;font-size:11px;} QToolButton#level:hover,QToolButton#level:focus{background:#edf4ff;} QToolButton#level:checked{color:#2364d1;font-weight:600;}
QRadioButton,QCheckBox{color:#353e4c;spacing:6px;} QScrollArea{border:0;background:transparent;} QFrame#rule{color:#e1e6ef;}
)");
}
} // namespace PanelStyle
