#include "memoaccess.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QtCore/qscopeguard.h>

#include <windows.h>
#include <bcrypt.h>

namespace Memo
{
namespace
{
constexpr auto settingsKey = "memo/lockPolicy";
constexpr int saltSize = 16;
constexpr int keySize = 32;
constexpr ULONGLONG rounds = 600000;

QByteArray passwordKey(const QString &password, const QByteArray &salt)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0)
        return {};
    const auto close = qScopeGuard([&] { BCryptCloseAlgorithmProvider(algorithm, 0); });
    auto bytes = password.toUtf8();
    const auto wipe = qScopeGuard([&] { SecureZeroMemory(bytes.data(), bytes.size()); });
    QByteArray key(keySize, Qt::Uninitialized);
    if (BCryptDeriveKeyPBKDF2(algorithm, reinterpret_cast<PUCHAR>(bytes.data()), ULONG(bytes.size()),
            reinterpret_cast<PUCHAR>(const_cast<char *>(salt.constData())), ULONG(salt.size()), rounds,
            reinterpret_cast<PUCHAR>(key.data()), ULONG(key.size()), 0) < 0)
    {
        SecureZeroMemory(key.data(), key.size());
        return {};
    }
    return key;
}
}

LockPolicy LockPolicy::load(QSettings &settings)
{
    LockPolicy policy;
    const auto json = QJsonDocument::fromJson(settings.value(settingsKey).toByteArray()).object();
    if (json.value("version").toInt() != 1)
        return policy;
    policy.enabled = json.value("enabled").toBool(true);
    policy.minutes = qBound(1, json.value("minutes").toInt(30), 1440);
    policy.salt = QByteArray::fromBase64(json.value("salt").toString().toLatin1());
    policy.digest = QByteArray::fromBase64(json.value("digest").toString().toLatin1());
    policy.useAppPassword = policy.hasPassword() && json.value("appPassword").toBool(false);
    return policy;
}

bool LockPolicy::save(QSettings &settings) const
{
    const QJsonObject json{{"version", 1}, {"enabled", enabled}, {"minutes", minutes}, {"appPassword", useAppPassword},
                           {"salt", QString::fromLatin1(salt.toBase64())}, {"digest", QString::fromLatin1(digest.toBase64())}};
    const auto previous = settings.value(settingsKey);
    settings.setValue(settingsKey, QJsonDocument(json).toJson(QJsonDocument::Compact));
    settings.sync();
    if (settings.status() == QSettings::NoError)
        return true;
    if (previous.isValid())
        settings.setValue(settingsKey, previous);
    else
        settings.remove(settingsKey);
    settings.sync();
    return false;
}

bool LockPolicy::hasPassword() const
{
    return salt.size() == saltSize && digest.size() == keySize;
}

bool LockPolicy::setPassword(const QString &password)
{
    QByteArray freshSalt(saltSize, Qt::Uninitialized);
    if (password.isEmpty() ||
        BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(freshSalt.data()), saltSize, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        return false;
    auto key = passwordKey(password, freshSalt);
    if (key.size() != keySize)
        return false;
    salt = std::move(freshSalt);
    digest = std::move(key);
    useAppPassword = true;
    return true;
}

bool LockPolicy::acceptsPassword(const QString &password) const
{
    if (!hasPassword() || password.isEmpty())
        return false;
    auto candidate = passwordKey(password, salt);
    if (candidate.size() != keySize)
        return false;
    const auto wipe = qScopeGuard([&] { SecureZeroMemory(candidate.data(), candidate.size()); });
    unsigned char difference = 0;
    for (int i = 0; i < keySize; ++i)
        difference |= static_cast<unsigned char>(candidate.at(i) ^ digest.at(i));
    return difference == 0;
}
}
