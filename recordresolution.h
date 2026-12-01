#pragma once
#include <QSize>
#include <QString>
#include <array>

struct RecordResolution
{
    const char *key;
    const char *label;
    QSize limit;

    QSize scaledSize(QSize source) const
    {
        if (limit.isEmpty() || (source.width() <= limit.width() && source.height() <= limit.height()))
            return source;
        const double scale = qMin(double(limit.width()) / source.width(), double(limit.height()) / source.height());
        return {qMax(1, qRound(source.width() * scale)), qMax(1, qRound(source.height() * scale))};
    }

    QSize encodedSize(QSize source) const
    {
        const auto s = scaledSize(source);
        return {s.width() + s.width() % 2, s.height() + s.height() % 2};
    }

    QString encoderFilter(QSize source) const
    {
        const QSize content = scaledSize(source), output = encodedSize(source);
        return QStringLiteral("scale=%1:%2,pad=%3:%4,setsar=1")
            .arg(content.width()).arg(content.height()).arg(output.width()).arg(output.height());
    }
};

inline constexpr RecordResolution defaultRecordResolution{"1080p", "1080p", {1920, 1080}};
inline constexpr std::array<RecordResolution, 5> recordResolutions{{
    {"720p", "720p", {1280, 720}}, defaultRecordResolution, {"1440p", "1440p", {2560, 1440}},
    {"2160p", "4K（2160p）", {3840, 2160}}, {"original", "原始分辨率", {}}
}};
inline const RecordResolution &recordResolution(const QString &key)
{
    for (const auto &preset : recordResolutions)
        if (key == QLatin1StringView(preset.key))
            return preset;
    return defaultRecordResolution;
}
