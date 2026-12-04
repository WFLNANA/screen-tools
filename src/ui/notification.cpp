#include "notification.h"
#include "panelstyle.h"

namespace PanelStyle
{
namespace
{
constexpr QMargins shadow{7, 6, 7, 9};
constexpr QMargins padding{8, 6, 10, 6};
constexpr int topGap = 6;
constexpr int symbolSize = 22;
constexpr int gap = 6;
}

Notification::Notification()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                           Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint)
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(shadow + padding);
    row->setSpacing(gap);
    symbol = new QLabel;
    symbol->setFixedSize(symbolSize, symbolSize);
    symbol->setAlignment(Qt::AlignCenter);
    row->addWidget(symbol);
    text = new QLabel;
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    row->addWidget(text);

    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, &Notification::dismiss);
    fade.setStartValue(0.0);
    fade.setEndValue(1.0);
    fade.setDuration(130);
    fade.setEasingCurve(QEasingCurve::OutCubic);
    connect(&fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        setWindowOpacity(value.toDouble());
    });
}

void Notification::attachTo(QWidget &topEdge)
{
    anchor = &topEdge;
    topEdge.window()->installEventFilter(this);
}

void Notification::showMessage(const QString &message, Tone tone)
{
    if (message.trimmed().isEmpty())
        return;
    origin = QCursor::pos();
    activeTone = tone;
    text->setText(message);
    setWindowTitle(message);
    setAccessibleName(message);
    reposition();
    refreshTheme();
    const bool animate = !isVisible() && motionEnabled();
    if (animate)
        setWindowOpacity(0);
    show();
    raise();
    if (animate)
        fade.start();
    QAccessibleEvent announcement(this, QAccessible::Alert);
    QAccessible::updateAccessibility(&announcement);
    timeout.start(tone == Tone::Warning ? 4300 : tone == Tone::Success ? 2300 : 3200);
}

void Notification::dismiss()
{
    timeout.stop();
    fade.stop();
    hide();
    setWindowOpacity(1);
}

void Notification::refreshTheme()
{
    const auto colors = qApp->palette();
    auto textPalette = colors;
    textPalette.setColor(QPalette::WindowText, colors.color(QPalette::Text));
    text->setPalette(textPalette);

    const qreal scale = devicePixelRatioF();
    QPixmap badge(qRound(symbolSize * scale), qRound(symbolSize * scale));
    badge.setDevicePixelRatio(scale);
    badge.fill(Qt::transparent);
    QPainter painter(&badge);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colors.color(QPalette::Midlight));
    painter.drawRoundedRect(QRectF(0, 0, symbolSize, symbolSize), 6, 6);
    const auto glyph = activeTone == Tone::Success ? Glyph::Check
                     : activeTone == Tone::Warning ? Glyph::Warning : Glyph::Info;
    icon(glyph, false, colors.color(QPalette::Link)).paint(&painter, QRect(3, 3, 16, 16));
    painter.end();
    symbol->setPixmap(badge);
    update();
}

void Notification::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintFloatingSurface(painter, QRectF(rect().marginsRemoved(shadow)), 12);
}

bool Notification::eventFilter(QObject *object, QEvent *event)
{
    if (isVisible() && anchor && object == anchor->window())
    {
        switch (event->type())
        {
        case QEvent::Show:
        case QEvent::WindowActivate:
            QTimer::singleShot(0, this, [this] {
                if (isVisible())
                {
                    reposition();
                    raise();
                }
            });
            break;
        case QEvent::Move:
        case QEvent::Resize:
            reposition();
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(object, event);
}

void Notification::reposition()
{
    const bool inPanel = anchor && anchor->isVisible() && !anchor->window()->isMinimized() &&
                         anchor->window()->isActiveWindow();
    auto *monitor = inPanel ? anchor->screen() : QGuiApplication::screenAt(origin);
    if (!monitor)
        monitor = QGuiApplication::primaryScreen();
    if (!monitor)
        return;
    if (screen() != monitor)
        setScreen(monitor);

    const QRect work = monitor->availableGeometry();
    const QRect panel = inPanel ? QRect(anchor->mapToGlobal(QPoint()), anchor->size()) : work;
    const int horizontalInsets = shadow.left() + shadow.right() + padding.left() + padding.right() + symbolSize + gap;
    const int maxWidth = qMax(1, qMin(440, qMin(panel.width(), work.width()) - horizontalInsets - 16));
    const int textWidth = qBound(1, text->fontMetrics().horizontalAdvance(text->text()) + 2, maxWidth);
    text->setFixedWidth(textWidth);
    const int contentHeight = qMax(symbolSize, text->heightForWidth(textWidth));
    resize(horizontalInsets + textWidth,
           shadow.top() + shadow.bottom() + padding.top() + padding.bottom() + contentHeight);
    const int x = qBound(work.left(), panel.center().x() - width() / 2, qMax(work.left(), work.right() - width() + 1));
    const int y = qMax(work.top(), panel.top()) + topGap - shadow.top();
    move(x, qMin(y, qMax(work.top(), work.bottom() - height() + 1)));
}
} // namespace PanelStyle
