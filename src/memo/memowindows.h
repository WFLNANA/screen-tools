#pragma once

#include <QString>
#include <QtGui/qwindowdefs.h>

namespace Memo
{
enum class Verification { Verified, Cancelled, Unavailable, Rejected };

Verification verifyWindowsHello(WId owner);
Verification verifyWindowsPassword(WId owner);
quint32 copyPrivateText(WId owner, const QString &text);
bool clearPrivateClipboard(WId owner, quint32 sequence);
}
