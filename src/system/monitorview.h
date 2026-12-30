#pragma once
#include "systemsampler.h"
#include <QColor>
#include <QList>
#include <QSize>
#include <QPainterPath>
#include <QStringList>
#include <array>

class QPainter;
class QSettings;

namespace Monitor
{
enum Metric
{
    Cpu,
    Gpu,
    Ram,
    Down,
    Up,
    CpuClock,
    UsedRam,
    FreeRam,
    Dedicated,
    Shared,
    Render,
    Encode,
    Decode,
    Temperature,
    Power,
    Fan,
    GpuClock,
    Disk,
    Read,
    Write,
    Drive,
    DriveFree,
    Battery,
    Uptime,
    Count
};
enum Style
{
    Strip,
    Gauges,
    Trends,
    Orbit,
    Segments,
    Tiles,
    Capsules,
    Dial,
    Ridges,
    Matrix,
    Spectrum,
    Layers
};
inline const QStringList styleNames{"数字条",   "仪表盘",   "趋势图",   "同心轨道", "分段刻度", "数据磁贴",
                                    "浮动胶囊", "精密指针", "山脊波形", "像素点阵", "时序频谱", "叠层曲线"};
inline const QStringList paletteNames{"跟随主题", "深海", "霜白", "松林", "琥珀"};

struct Options
{
    QList<Metric> items{Cpu, Gpu, Ram, Down, Up};
    int palette = 0, scale = 100, opacity = 100, backgroundOpacity = 100;
    bool pinned = true, snap = true, through = false;
    QString fontFamily;
    int fontSize = 16, radius = -1, spacing = 0, borderWidth = 1;
    bool blur = false;
    QColor surface, text, accent, border;
    std::array<QColor, Count> inks;
    static Options read(QSettings &s);
    void write(QSettings &s) const;
    static Options load();
    void save() const;
};

struct Colors
{
    QColor surface, text, muted, rule;
    std::array<QColor, Count> inks;
};

Colors colors(const Options &options);
QString title(Metric metric);
QString description(Metric metric);

class View
{
    struct Frame
    {
        qint64 time;
        std::array<double, Count> values;
    };
    QList<Frame> history;
    double normalized(Metric metric, double value) const;

  public:
    SystemSample latest;
    void append(const SystemSample &sample, qint64 now);
    QString value(Metric metric) const;
    QString summary(const Options &options) const;
    QSize extent(const Options &options, int style) const;
    QPainterPath silhouette(const Options &options, int style) const;
    void paint(QPainter &p, const Options &options, int style) const;
};
} // namespace Monitor
