#pragma once

#include <QtWidgets>
#include <array>
#include <functional>

// A non-activating top-level surface: the last foreground window stays the capture target.
class Skyline final : public QWidget
{
  public:
    enum class Action
    {
        Area,
        Full,
        Long,
        Record,
        Panel,
        Extract,
        Color,
        Pin,
        Memo,
        Timed,
        Folder,
        Alarm,
        Health,
        System,
        Plugins,
        Count
    };
    explicit Skyline(QSettings &settings);
    void setRunning(bool enabled);
    void dismiss();
    std::function<QPoint()> pointerPosition = [] { return QCursor::pos(); };
    std::function<bool()> blocked;
    std::function<void(Action)> triggered;

  private:
    static constexpr int slotsCount = 9;
    using Order = std::array<Action, slotsCount>;
    struct Tag
    {
        qreal x = 0, hover = 0;
        QRectF hit;
    };
    QSettings &cfg;
    QImage icons;
    Order order, beforeDrag;
    std::array<Tag, int(Action::Count)> tags{};
    QTimer watcher, animate, leaveDelay;
    QPointer<QScreen> current;
    QElapsedTimer sinceOpen, frameTime;
    QVariantAnimation slide;
    qreal spacing = 0, span = 0, depth = 0, unit = 0;
    Action hovered = Action::Count, pressed = Action::Count;
    QPointF pressPos, dragPos;
    bool dragging = false, menuOpen = false, armed = true, motion = true;
    void poll();
    void reveal(QScreen *screen);
    void retract();
    void advance();
    void saveOrder();
    void cancelDrag();
    void choose(Action action);
    void hover(Action action);
    Action tagAt(QPointF p) const;
    qreal target(int i) const;
    qreal cord(qreal x) const;
    void paintTag(QPainter &p, Action action, int slot);
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void leaveEvent(QEvent *event) override;
    bool nativeEvent(const QByteArray &type, void *message, qintptr *result) override;
};
