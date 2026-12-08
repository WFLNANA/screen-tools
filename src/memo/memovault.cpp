#include "memovault.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QtCore/qscopeguard.h>

#include <windows.h>
#include <dpapi.h>

namespace Memo
{
namespace
{
const Template templates[]{
    {"account", "账号密码", {{"platform", "平台"}, {"login", "登录账号", Mask::Login},
                             {"password", "密码", Mask::Hidden}, {"site", "网站"}}},
    {"identity", "身份证", {{"holder", "姓名", Mask::Hidden}, {"number", "身份证号", Mask::Tail},
                            {"expiry", "有效期", Mask::Hidden}}},
    {"bank", "银行卡", {{"platform", "银行"}, {"holder", "持卡人", Mask::Hidden},
                        {"number", "卡号", Mask::Tail}, {"expiry", "有效期", Mask::Hidden}}},
    {"member", "会员卡", {{"platform", "商家"}, {"number", "会员卡号", Mask::Tail},
                          {"level", "会员等级"}, {"expiry", "有效期"}}},
};
constexpr qsizetype maxFileSize = 8 * 1024 * 1024;
constexpr int vaultVersion = 1;

QJsonObject serialize(const Record &record)
{
    QJsonObject fields;
    for (const auto &field : recordTemplate(record.type).fields)
        fields.insert(QLatin1StringView(field.key), record.fields.value(QLatin1StringView(field.key)));
    return {{"id", record.id.toString(QUuid::WithoutBraces)}, {"type", recordTemplate(record.type).key},
            {"title", record.title}, {"notes", record.notes}, {"fields", fields},
            {"updated", record.updated.toUTC().toString(Qt::ISODateWithMs)}};
}

bool deserialize(const QJsonValue &value, Record &record)
{
    const auto object = value.toObject();
    record.id = QUuid(object.value("id").toString());
    record.title = object.value("title").toString();
    record.notes = object.value("notes").toString();
    record.updated = QDateTime::fromString(object.value("updated").toString(), Qt::ISODateWithMs);
    if (record.id.isNull() || record.title.trimmed().isEmpty() || !record.updated.isValid() ||
        !object.value("notes").isString() || !object.value("fields").isObject())
        return false;

    const auto kind = object.value("type").toString();
    const auto fields = object.value("fields").toObject();
    for (int i = 0; i < int(std::size(templates)); ++i)
    {
        if (kind != QLatin1StringView(templates[i].key))
            continue;
        record.type = static_cast<Type>(i);
        for (const auto &field : templates[i].fields)
        {
            const auto key = QString::fromLatin1(field.key);
            const auto entry = fields.value(key);
            if (!entry.isString())
                return false;
            record.fields.insert(key, entry.toString());
        }
        return true;
    }
    return false;
}
}

const Template &recordTemplate(Type type)
{
    return templates[static_cast<int>(type)];
}

QString maskedValue(const QString &value, Mask mask)
{
    if (value.isEmpty())
        return QStringLiteral("未填写");
    if (mask == Mask::Plain)
        return value;
    if (mask == Mask::Tail)
    {
        const auto compact = QString(value).remove(u' ').remove(u'-');
        if (compact.size() > 4)
            return QStringLiteral("•••• ") + compact.right(4);
    }
    if (mask == Mask::Login)
    {
        const auto at = value.lastIndexOf(u'@');
        if (at > 0 && at < value.size() - 1)
            return (at > 2 ? value.left(2) : QString{}) + QStringLiteral("•••") + value.mid(at);
    }
    return QStringLiteral("••••••••");
}

Vault::Vault(QString filePath) : path(std::move(filePath))
{
}

Vault::~Vault() = default;

bool Vault::open(QString &error)
{
    if (sessionLock)
        return true;
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
    {
        error = "无法创建备忘录存储目录，请检查当前 Windows 用户的目录权限。";
        return false;
    }
    auto lock = std::make_unique<QLockFile>(path + ".lock");
    lock->setStaleLockTime(0);
    if (!lock->tryLock())
    {
        error = "无法打开备忘录。请关闭其他已打开的备忘录，或检查存储目录权限后重试。";
        return false;
    }
    QFile file(path);
    if (!file.exists() && !QFileInfo(path).isSymLink())
    {
        sessionLock = std::move(lock);
        return true;
    }
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > maxFileSize)
    {
        error = "无法读取备忘录文件，请检查文件权限和完整性。";
        return false;
    }
    auto encrypted = file.read(maxFileSize + 1);
    if (file.error() != QFileDevice::NoError || encrypted.isEmpty() || encrypted.size() > maxFileSize)
    {
        error = "无法读取备忘录文件，请检查文件权限和完整性。";
        return false;
    }
    DATA_BLOB input{DWORD(encrypted.size()), reinterpret_cast<BYTE *>(encrypted.data())}, plaintext{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plaintext))
    {
        error = "Windows 无法解密此备忘录，请使用最初保存记录的 Windows 账户。";
        return false;
    }
    const auto freePlaintext = qScopeGuard([&] {
        SecureZeroMemory(plaintext.pbData, plaintext.cbData);
        LocalFree(plaintext.pbData);
    });
    const auto view = QByteArray::fromRawData(reinterpret_cast<char *>(plaintext.pbData), plaintext.cbData);
    const auto root = QJsonDocument::fromJson(view).object();
    if (root.value("version").toInt() != vaultVersion || !root.value("records").isArray())
    {
        error = "备忘录格式无法识别，请使用兼容版本打开原文件。";
        return false;
    }
    QSet<QUuid> ids;
    QList<Record> loaded;
    for (const auto &value : root.value("records").toArray())
    {
        Record entry;
        if (!deserialize(value, entry) || ids.contains(entry.id))
        {
            error = "备忘录中有无法读取的记录，原文件已保留。";
            return false;
        }
        ids.insert(entry.id);
        loaded.append(std::move(entry));
    }
    items = std::move(loaded);
    sessionLock = std::move(lock);
    return true;
}

void Vault::close()
{
    items.clear();
    items.squeeze();
    sessionLock.reset();
}

bool Vault::save(Record record, QString &error)
{
    record.title = record.title.trimmed();
    if (record.title.isEmpty())
    {
        error = "请输入便于识别的记录名称。";
        return false;
    }
    auto replacement = items;
    if (record.id.isNull())
        record.id = QUuid::createUuid();
    else if (!replacement.removeIf([&](const Record &entry) { return entry.id == record.id; }))
    {
        error = "这条记录已不可用，请重新打开备忘录后重试。";
        return false;
    }
    record.updated = QDateTime::currentDateTimeUtc();
    replacement.prepend(std::move(record));
    return commit(std::move(replacement), error);
}

bool Vault::remove(const QUuid &id, QString &error)
{
    auto replacement = items;
    if (!replacement.removeIf([&](const Record &entry) { return entry.id == id; }))
    {
        error = "这条记录已不可用，请重新打开备忘录后重试。";
        return false;
    }
    return commit(std::move(replacement), error);
}

bool Vault::commit(QList<Record> replacement, QString &error)
{
    if (!sessionLock)
    {
        error = "备忘录已锁定，请解锁后重试。";
        return false;
    }
    QJsonArray records;
    for (const auto &record : replacement)
        records.append(serialize(record));
    const QJsonObject root{{"version", vaultVersion}, {"records", records}};
    auto plaintext = QJsonDocument(root).toJson(QJsonDocument::Compact);
    const auto erasePlaintext = qScopeGuard([&] { SecureZeroMemory(plaintext.data(), plaintext.size()); });
    if (plaintext.size() >= maxFileSize)
    {
        error = "备忘录已达到本地存储上限，请减少备注内容或删除不需要的记录。";
        return false;
    }
    DATA_BLOB input{DWORD(plaintext.size()), reinterpret_cast<BYTE *>(plaintext.data())}, encrypted{};
    if (!CryptProtectData(&input, L"Jian Assistant Memo v1", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &encrypted))
    {
        error = "Windows 无法加密备忘录，请重试。";
        return false;
    }
    const auto freeEncrypted = qScopeGuard([&] { LocalFree(encrypted.pbData); });
    if (encrypted.cbData > maxFileSize)
    {
        error = "备忘录已达到本地存储上限，请减少备注内容或删除不需要的记录。";
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char *>(encrypted.pbData), encrypted.cbData) != encrypted.cbData ||
        !file.commit())
    {
        error = "无法保存备忘录，请检查磁盘空间和目录权限后重试。";
        return false;
    }
    items = std::move(replacement);
    return true;
}
}
