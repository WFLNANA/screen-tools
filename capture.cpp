#include "capture.h"
#include <QtGui/qscreen_platform.h>
#include <stdexcept>
#include <windows.h>

DesktopFrame freezeDesktop()
{
    DesktopFrame f;
    for (auto *screen : QGuiApplication::screens())
    {
        auto *platform = screen->nativeInterface<QNativeInterface::QWindowsScreen>();
        MONITORINFO monitor{};
        monitor.cbSize = sizeof monitor;
        if (!platform || !GetMonitorInfoW(platform->handle(), &monitor))
            throw std::runtime_error("无法读取显示器的物理坐标。");
        const auto &r = monitor.rcMonitor;
        QRect native(r.left, r.top, r.right - r.left, r.bottom - r.top);
        f.monitors.append({screen, native});
        f.bounds = f.bounds.united(native);
    }
    f.image = QImage(f.bounds.size(), QImage::Format_RGB32);
    if (f.image.isNull())
        throw std::runtime_error("无法分配桌面图像。");
    f.image.fill(Qt::black);
    QPainter painter(&f.image);
    for (const auto &tile : f.monitors)
    {
        auto shot = tile.screen->grabWindow(0).toImage();
        if (shot.isNull())
            throw std::runtime_error("显示器暂时无法截图。");
        shot.setDevicePixelRatio(1);
        painter.drawImage(tile.physical.translated(-f.bounds.topLeft()), shot);
    }
    return f;
}

static QPoint cursorPx()
{
    POINT p{};
    GetCursorPos(&p);
    return {int(p.x), int(p.y)};
}
struct Selection
{
    QPoint start;
    QRect rect;
    bool dragging = false;
    QEventLoop loop;
    QList<QWidget *> views;
};
class Overlay final : public QWidget
{
    const DesktopFrame &f;
    MonitorTile tile;
    Selection &s;

  public:
    Overlay(const DesktopFrame &frame, MonitorTile t, Selection &state)
        : QWidget(nullptr, Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint), f(frame), tile(t), s(state)
    {
        setScreen(tile.screen);
        setGeometry(tile.screen->geometry());
        setCursor(Qt::CrossCursor);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        auto area = tile.physical.translated(-f.bounds.topLeft());
        p.drawImage(rect(), f.image, area);
        p.fillRect(rect(), QColor(8, 18, 25, 115));
        auto r = s.rect.intersected(tile.physical);
        if (!r.isEmpty())
        {
            QRect local = r.translated(-tile.physical.topLeft());
            double sx = double(width()) / tile.physical.width(), sy = double(height()) / tile.physical.height();
            QRectF dest(local.x() * sx, local.y() * sy, local.width() * sx, local.height() * sy);
            p.drawImage(dest, f.image, r.translated(-f.bounds.topLeft()));
            p.setPen(QPen(QColor("#66e3cc"), 2));
            p.drawRect(dest.adjusted(1, 1, -1, -1));
        }
        QString tip = s.dragging ? QString("%1 × %2 px").arg(s.rect.width()).arg(s.rect.height())
                                 : QStringLiteral("拖动选择区域    ·    Esc 取消");
        auto box = p.fontMetrics().boundingRect(tip).adjusted(-12, -8, 12, 8);
        box.moveTopLeft({16, 16});
        p.fillRect(box, QColor("#18373b"));
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter, tip);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::RightButton)
        {
            s.rect = {};
            s.loop.quit();
            return;
        }
        if (e->button() == Qt::LeftButton)
        {
            s.start = cursorPx();
            s.dragging = true;
            grabMouse();
        }
    }
    void updateRect()
    {
        s.rect = QRect(s.start, cursorPx()).normalized().intersected(f.bounds);
        for (auto *w : s.views)
            w->update();
    }
    void mouseMoveEvent(QMouseEvent *) override
    {
        if (s.dragging)
            updateRect();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && s.dragging)
        {
            updateRect();
            releaseMouse();
            s.dragging = false;
            if (s.rect.width() > 1 && s.rect.height() > 1)
                s.loop.quit();
        }
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape)
        {
            s.rect = {};
            s.loop.quit();
        }
    }
};
std::optional<QRect> pickRegion(const DesktopFrame &frame)
{
    Selection s;
    for (auto t : frame.monitors)
    {
        auto *w = new Overlay(frame, t, s);
        s.views << w;
        w->showFullScreen();
    }
    if (s.views.isEmpty())
        return {};
    s.views.last()->activateWindow();
    s.loop.exec();
    qDeleteAll(s.views);
    if (s.rect.isEmpty())
        return {};
    return s.rect;
}

struct Mark
{
    int tool;
    QPoint a, b;
    QString text;
};
class Canvas final : public QWidget
{
    QImage base;
    QList<Mark> marks;
    bool drawing = false;
    Mark live{};
    QRect target() const
    {
        QSize size = base.size().scaled(this->size(), Qt::KeepAspectRatio);
        return QRect(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size);
    }
    QPoint point(QPoint where) const
    {
        auto t = target();
        return {qBound(0, (where.x() - t.x()) * base.width() / qMax(1, t.width()), base.width() - 1),
                qBound(0, (where.y() - t.y()) * base.height() / qMax(1, t.height()), base.height() - 1)};
    }
    void drawMark(QPainter &p, const Mark &m) const
    {
        const int stroke = qBound(2, base.width() / 450, 8);
        p.setPen(QPen(QColor("#ee493e"), stroke, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        if (m.tool == 0)
            p.drawRect(QRect(m.a, m.b).normalized());
        if (m.tool == 1)
        {
            QLineF line(m.a, m.b);
            p.drawLine(line);
            if (line.length() > 0)
            {
                QLineF head(m.b, m.a);
                head.setLength(qMin(line.length(), double(stroke * 5)));
                head.setAngle(head.angle() + 30);
                p.drawLine(head);
                head.setAngle(head.angle() - 60);
                p.drawLine(head);
            }
        }
        if (m.tool == 2)
        {
            QFont font = p.font();
            font.setPixelSize(qMax(18, stroke * 7));
            font.setBold(true);
            p.setFont(font);
            p.drawText(m.a, m.text);
        }
    }

  public:
    int tool = 0;
    explicit Canvas(QImage img) : base(std::move(img))
    {
        setMinimumSize(200, 120);
        setCursor(Qt::CrossCursor);
    }
    void undo()
    {
        if (!marks.isEmpty())
            marks.removeLast();
        update();
    }
    QImage result() const
    {
        QImage out = base.copy();
        QPainter p(&out);
        p.setRenderHint(QPainter::Antialiasing);
        for (auto &m : marks)
            drawMark(p, m);
        return out;
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#263337"));
        QRect t = target();
        p.drawImage(t, base);
        p.translate(t.topLeft());
        p.scale(double(t.width()) / base.width(), double(t.height()) / base.height());
        p.setClipRect(base.rect());
        p.setRenderHint(QPainter::Antialiasing);
        for (auto &m : marks)
            drawMark(p, m);
        if (drawing)
            drawMark(p, live);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton || !target().contains(e->position().toPoint()))
            return;
        QPoint a = point(e->position().toPoint());
        live = {tool, a, a, {}};
        if (tool == 2)
        {
            bool ok;
            live.text = QInputDialog::getText(this, "文字标注", "输入文字", QLineEdit::Normal, {}, &ok);
            if (ok && !live.text.isEmpty())
                marks << live;
        }
        else
            drawing = true;
        update();
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (drawing)
        {
            live.b = point(e->position().toPoint());
            update();
        }
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (drawing && e->button() == Qt::LeftButton)
        {
            live.b = point(e->position().toPoint());
            marks << live;
            drawing = false;
            update();
        }
    }
};
void editScreenshot(QImage image, QString dir, QWidget *parent)
{
    QDialog dlg(parent);
    dlg.setWindowTitle("截图编辑");
    dlg.resize(840, 580);
    auto *layout = new QVBoxLayout(&dlg);
    auto *canvas = new Canvas(std::move(image));
    layout->addWidget(canvas, 1);
    auto *bar = new QHBoxLayout;
    layout->addLayout(bar);
    auto *group = new QButtonGroup(&dlg);
    for (QString name : QStringList{"矩形", "箭头", "文字"})
    {
        auto *b = new QPushButton(name);
        bar->addWidget(b);
        b->setCheckable(true);
        int id = group->buttons().size();
        group->addButton(b, id);
        b->setChecked(id == 0);
    }
    QObject::connect(group, &QButtonGroup::idClicked, &dlg, [=](int id) { canvas->tool = id; });
    auto *undo = new QPushButton("撤销");
    undo->setShortcut(QKeySequence::Undo);
    bar->addWidget(undo);
    QObject::connect(undo, &QPushButton::clicked, canvas, &Canvas::undo);
    bar->addStretch();
    auto *copy = new QPushButton("复制");
    copy->setShortcut(QKeySequence::Copy);
    bar->addWidget(copy);
    QObject::connect(copy, &QPushButton::clicked, &dlg, [&] {
        QGuiApplication::clipboard()->setImage(canvas->result());
        dlg.accept();
    });
    auto *save = new QPushButton("保存 PNG");
    save->setShortcut(QKeySequence::Save);
    bar->addWidget(save);
    QObject::connect(save, &QPushButton::clicked, &dlg, [&] {
        QDir().mkpath(dir);
        QString path = QFileDialog::getSaveFileName(
            &dlg, "保存截图", dir + "/截图_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + ".png",
            "PNG (*.png)");
        if (path.isEmpty())
            return;
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && canvas->result().save(&file, "PNG") && file.commit())
            dlg.accept();
        else
            QMessageBox::warning(&dlg, "保存失败", file.errorString());
    });
    dlg.exec();
}
