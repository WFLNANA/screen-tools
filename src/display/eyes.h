#pragma once
#include <QtCore>
class Eyes
{
    QSet<QString> yielded;
    QString file, session;
    QJsonObject records;
    void save();
    QString restore(bool gamma, bool color);

  public:
    Eyes();
    QString gamma(int strength);
    void allowGammaRetry() { yielded.clear(); }
    QString green(bool enabled);
    QString reset()
    {
        return restore(true, true);
    }
    bool hasGamma() const;
    bool hasGreen() const
    {
        return records.contains("window");
    }
};
