#pragma once

#include <QList>
#include <QWidget>
#include <QPoint>
#include <QRect>
#include <QString>
#include <optional>

class QScreen;
class QWidget;

struct DesktopDisplay
{
    QString device;
    QRect bounds;
    bool primary = false;
};

class DisplayPreview final : public QWidget
{
    QList<DesktopDisplay> screens;
    QStringList selected;
    bool multi = false;
    bool customized = false;
    void paintEvent(QPaintEvent *) override;
    void rebuild();

  public:
    DisplayPreview();
    void refresh();
    void setMulti(bool enabled);
    QList<DesktopDisplay> selection(const QList<DesktopDisplay> &available) const;
};

QList<DesktopDisplay> desktopDisplays();
std::optional<DesktopDisplay> desktopDisplayFor(QScreen &screen);
QList<DesktopDisplay> defaultCaptureDisplays(const QList<DesktopDisplay> &displays,
                                             std::optional<QPoint> cursor, bool multi);
QList<DesktopDisplay> chooseCaptureDisplays(const QList<DesktopDisplay> &displays,
                                            const QList<DesktopDisplay> &initial, const QString &title, QWidget *parent);
bool displayAvailable(const DesktopDisplay &display, const QList<DesktopDisplay> &available);
bool selectedDisplaysAvailable(const QList<DesktopDisplay> &selected,
                               const QList<DesktopDisplay> &available);
QList<QRect> displayBounds(const QList<DesktopDisplay> &displays);
QList<QRect> displayMasks(const QRect &area, const QList<QRect> &displays);
