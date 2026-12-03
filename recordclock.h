#pragma once
#include <QString>

inline QString recordingTimeText(qint64 elapsedMs, qint64 limitMs)
{
    const bool limited = limitMs > 0;
    const auto seconds = limited ? (qMax(qint64(0), limitMs - elapsedMs) + 999) / 1000 : elapsedMs / 1000;
    const auto clock = QString("%1:%2").arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
    const auto hours = seconds >= 3600 ? QString::number(seconds / 3600) + ':' : QString();
    return (limited ? "剩余 " : "已录 ") + hours + clock;
}
