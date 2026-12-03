#pragma once

#include <QDate>
#include <QString>
#include <QVector>

namespace CalendarData
{
struct Holiday
{
    const char *name;
    QDate first;
    QDate last;
};

struct Day
{
    QString lunar;
    QString lunarShort;
    QString yearName;
    QString zodiac;
    QString sign;
    QString solarTerm;
    QString festival;
    QString holiday;
    QString moon;
    bool rest = false;
    bool work = false;
};

const QVector<Holiday> &holidays();
Day day(QDate date);
}
