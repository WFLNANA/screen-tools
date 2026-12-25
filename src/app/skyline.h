#pragma once

#include <QtWidgets>
#include <array>
#include <functional>

// Desktop, editor and trial share geometry, painting and animation.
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
        Count,
        More
    };
    enum class Edge
    {
        Top,
        Left,
        Right
    };
    enum class Effect
    {
        Swing,
        Slide,
        Fade,
        None
    };
    enum class Mode
    {
        Desktop,
        Editor,
        Trial
    };
    using Order = QList<Action>;
    struct Options
    {
        bool enabled = true, quiet = true, labels = true, zoom = true;
        Edge edge = Edge::Top;
        Effect effect = Effect::Swing;
        static constexpr int minSize = 12, maxSize = 144;
        static constexpr int minGap = 0, maxGap = 240;
        static constexpr int minTextSize = 8, maxTextSize = 48;
        static constexpr int automaticTopDistance = -1, maxTopDistance = 480;
        int wait = 150, hideDelay = 300, size = 40, radius = 18, gap = 36, enter = 330, exit = 210;
        static constexpr int minCardScale = 50, maxCardScale = 200;
        int textSize = 14, topDistance = automaticTopDistance, cardScale = 100;
        Order order{Action::Area,    Action::Full,  Action::Long, Action::Record, Action::Panel,
                    Action::Extract, Action::Color, Action::Pin,  Action::Memo};
    };
    explicit Skyline(QSettings &settings);
    Skyline(Mode mode, QWidget *parent);
    static QString label(Action action);
    static QImage artwork(Action action);
    const Options &options() const
    {
        return opt;
    }
    void configure(const Options &value);
    void replay();
    void setRunning(bool enabled);
    void dismiss();
    std::function<QPoint()> pointerPosition = [] { return QCursor::pos(); };
    std::function<bool()> blocked;
    std::function<void(Action)> triggered;
    std::function<void(const Order &)> reordered;
    std::function<void()> openSettings;
    static bool fullscreenOn(const QScreen &screen);

  private:
    struct Tag
    {
        qreal x = 0, hover = 0;
        QRectF hit;
    };
    Mode mode;
    QSettings *cfg = nullptr;
    Options opt;
    Order shown, beforeDrag;
    std::array<Tag, int(Action::More) + 1> tags{};
    QTimer watcher, animate, leaveDelay;
    QPointer<QScreen> current, pending;
    QElapsedTimer sinceOpen, frameTime, dwell, screenCheck;
    QVariantAnimation slide;
    qreal spacing = 0, span = 0, depth = 0, unit = 0, scale = 1, extent = 0;
    Action hovered = Action::Count, pressed = Action::Count;
    QPointF pressPos, dragPos;
    int selected = 0;
    bool dragging = false, menuOpen = false, armed = true, motion = true, replaying = false;
    bool vertical() const
    {
        return opt.edge != Edge::Top;
    }
    qreal axis(QPointF p) const
    {
        return vertical() ? p.y() : p.x();
    }
    qreal length() const
    {
        return vertical() ? height() : width();
    }
    QPointF point(qreal along, qreal across) const;
    qreal distance(QPointF p, QSize bounds) const;
    void layoutTags(QSize bounds);
    void poll();
    void reveal(QScreen *screen);
    void retract();
    void advance();
    void saveOrder();
    void cancelDrag();
    void choose(Action action);
    void hover(Action action);
    void editMenu(Action action, QPoint global);
    void moreMenu(QPoint global);
    Action tagAt(QPointF p) const;
    qreal target(int i) const;
    qreal cord(qreal x) const;
    void paintTag(QPainter &p, Action action, int slot);
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void leaveEvent(QEvent *event) override;
    bool nativeEvent(const QByteArray &type, void *message, qintptr *result) override;
};

void addSkylinePage(QVBoxLayout &layout, Skyline &desktop, QHBoxLayout &titleRow);
