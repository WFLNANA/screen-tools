#pragma once

#include <QByteArray>
#include <QString>

class QSettings;

namespace Memo
{
struct LockPolicy
{
    bool enabled = true;
    bool useAppPassword = false;
    int minutes = 30;
    QByteArray salt, digest;

    static LockPolicy load(QSettings &settings);
    bool save(QSettings &settings) const;
    bool setPassword(const QString &password);
    bool acceptsPassword(const QString &password) const;
    bool hasPassword() const;
};
}
