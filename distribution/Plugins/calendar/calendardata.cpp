#include "calendardata.h"

#include <QDateTime>
#include <icu.h>
#include <array>
#include <memory>

namespace CalendarData
{
const QVector<Holiday> &holidays()
{
    // 国办发明电〔2025〕7号、〔2026〕10号。
    static const QVector<Holiday> dates{
        {"元旦", {2026, 1, 1}, {2026, 1, 3}}, {"春节", {2026, 2, 15}, {2026, 2, 23}},
        {"清明节", {2026, 4, 4}, {2026, 4, 6}}, {"劳动节", {2026, 5, 1}, {2026, 5, 5}},
        {"端午节", {2026, 6, 19}, {2026, 6, 21}}, {"中秋节", {2026, 9, 25}, {2026, 9, 27}},
        {"国庆节", {2026, 10, 1}, {2026, 10, 7}},
        {"元旦", {2027, 1, 1}, {2027, 1, 3}}, {"春节", {2027, 2, 5}, {2027, 2, 13}},
        {"清明节", {2027, 4, 3}, {2027, 4, 5}}, {"劳动节", {2027, 5, 1}, {2027, 5, 5}},
        {"端午节", {2027, 6, 9}, {2027, 6, 9}}, {"中秋节", {2027, 9, 15}, {2027, 9, 15}},
        {"国庆节", {2027, 10, 1}, {2027, 10, 7}},
    };
    return dates;
}

namespace
{
const std::array<QDate, 11> workDays{{
    {2026, 1, 4}, {2026, 2, 14}, {2026, 2, 28}, {2026, 5, 9}, {2026, 9, 20}, {2026, 10, 10},
    {2027, 1, 31}, {2027, 2, 14}, {2027, 5, 8}, {2027, 9, 26}, {2027, 10, 9},
}};

QString solarTerm(QDate date)
{
    static const char *const names[]{"小寒", "大寒", "立春", "雨水", "惊蛰", "春分", "清明", "谷雨",
                                    "立夏", "小满", "芒种", "夏至", "小暑", "大暑", "立秋", "处暑",
                                    "白露", "秋分", "寒露", "霜降", "立冬", "小雪", "大雪", "冬至"};
    // 公历日期来自香港天文台《公历与农历日期对照表》。
    static const int days[][24]{
        {5, 20, 4, 18, 5, 20, 5, 20, 5, 21, 5, 21, 7, 23, 7, 23, 7, 23, 8, 23, 7, 22, 7, 22},
        {5, 20, 4, 19, 6, 21, 5, 20, 6, 21, 6, 21, 7, 23, 8, 23, 8, 23, 8, 23, 7, 22, 7, 22},
    };
    const int year = date.year() - 2026;
    if (year < 0 || year >= int(std::size(days)))
        return {};
    const int first = (date.month() - 1) * 2;
    for (int i : {first, first + 1})
        if (date.day() == days[year][i])
            return QString::fromUtf8(names[i]);
    return {};
}

QString zodiacSign(QDate date)
{
    static const int starts[]{20, 19, 21, 20, 21, 22, 23, 23, 23, 24, 23, 22};
    static const char *const signs[]{"摩羯座", "水瓶座", "双鱼座", "白羊座", "金牛座", "双子座",
                                    "巨蟹座", "狮子座", "处女座", "天秤座", "天蝎座", "射手座"};
    const int month = date.month();
    return QString::fromUtf8(signs[(month - (date.day() < starts[month - 1] ? 1 : 0)) % 12]);
}

void fillLunar(QDate date, Day &result)
{
    struct CalendarCloser
    {
        void operator()(UCalendar *calendar) const { ucal_close(calendar); }
    };
    UErrorCode status = U_ZERO_ERROR;
    static const UChar zone[]{'A', 's', 'i', 'a', '/', 'S', 'h', 'a', 'n', 'g', 'h', 'a', 'i'};
    std::unique_ptr<UCalendar, CalendarCloser> calendar(
        ucal_open(zone, int(std::size(zone)), "zh_CN@calendar=chinese", UCAL_DEFAULT, &status));
    if (U_FAILURE(status) || !calendar)
        return;
    // UTC 04:00 is noon on the requested Chinese civil date.
    ucal_setMillis(calendar.get(), QDateTime(date, QTime(4, 0), Qt::UTC).toMSecsSinceEpoch(), &status);
    const int month = ucal_get(calendar.get(), UCAL_MONTH, &status);
    const int day = ucal_get(calendar.get(), UCAL_DATE, &status);
    const int year = ucal_get(calendar.get(), UCAL_YEAR, &status) - 1;
    const bool leap = ucal_get(calendar.get(), UCAL_IS_LEAP_MONTH, &status) != 0;
    if (U_FAILURE(status) || month < 0 || month > 11 || day < 1 || day > 30 || year < 0 || year >= 60)
        return;

    static const QString months[]{QStringLiteral("正"), QStringLiteral("二"), QStringLiteral("三"),
                                 QStringLiteral("四"), QStringLiteral("五"), QStringLiteral("六"),
                                 QStringLiteral("七"), QStringLiteral("八"), QStringLiteral("九"),
                                 QStringLiteral("十"), QStringLiteral("十一"), QStringLiteral("腊")};
    static const char *const days[]{"初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
                                   "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
                                   "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"};
    const QString monthName = (leap ? QStringLiteral("闰") : QString{}) + months[month] + QStringLiteral("月");
    const QString dayName = QString::fromUtf8(days[day - 1]);
    result.lunar = monthName + dayName;
    result.lunarShort = day == 1 ? monthName : dayName;
    const QString stems = QStringLiteral("甲乙丙丁戊己庚辛壬癸");
    const QString branches = QStringLiteral("子丑寅卯辰巳午未申酉戌亥");
    const QString animals = QStringLiteral("鼠牛虎兔龙蛇马羊猴鸡狗猪");
    result.yearName = QString(stems[year % 10]) + branches[year % 12] + QStringLiteral("年");
    result.zodiac = animals[year % 12];
    static const char *const phases[]{"新月", "娥眉月", "上弦月附近", "盈凸月", "满月附近", "亏凸月", "下弦月附近", "残月"};
    result.moon = QString::fromUtf8(phases[((day - 1) * 8 + 15) / 30 % 8]);
    if (leap)
        return;
    if (month == 11 && day >= 29)
    {
        ucal_add(calendar.get(), UCAL_DATE, 1, &status);
        if (ucal_get(calendar.get(), UCAL_MONTH, &status) == 0 && U_SUCCESS(status))
            result.festival = QStringLiteral("除夕");
    }
    if (month == 0 && day == 1) result.festival = QStringLiteral("春节");
    if (month == 0 && day == 15) result.festival = QStringLiteral("元宵节");
    if (month == 4 && day == 5) result.festival = QStringLiteral("端午节");
    if (month == 6 && day == 7) result.festival = QStringLiteral("七夕");
    if (month == 7 && day == 15) result.festival = QStringLiteral("中秋节");
    if (month == 8 && day == 9) result.festival = QStringLiteral("重阳节");
}
}

Day day(QDate date)
{
    Day result;
    if (!date.isValid())
        return result;
    result.sign = zodiacSign(date);
    result.solarTerm = solarTerm(date);
    fillLunar(date, result);
    if (date.month() == 1 && date.day() == 1) result.festival = QStringLiteral("元旦");
    if (date.month() == 5 && date.day() == 1) result.festival = QStringLiteral("劳动节");
    if (date.month() == 10 && date.day() == 1) result.festival = QStringLiteral("国庆节");
    for (const auto &holiday : holidays())
        if (date >= holiday.first && date <= holiday.last)
        {
            result.rest = true;
            result.holiday = QString::fromUtf8(holiday.name);
            break;
        }
    for (QDate workDay : workDays)
        if (date == workDay)
            result.work = true;
    return result;
}
}
