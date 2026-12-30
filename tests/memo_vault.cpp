#include "memo/memovault.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <windows.h>
#include <dpapi.h>

#define CHECK(condition)                                                                                                \
    do                                                                                                                  \
    {                                                                                                                   \
        if (!(condition))                                                                                               \
            qFatal("Check failed at line %d: %s", __LINE__, #condition);                                                 \
    } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const auto path = temp.filePath("private/memo.dat");
    Memo::Vault vault(path), other(path);
    QString error;
    Memo::Record record;
    record.title = "虚构云盘";
    record.credentials = {{"first@example.test", "fake-test-secret-4782"}, {"second@example.test", "fake-test-secret-9031"}};
    CHECK(!vault.save(record, error));
    CHECK(vault.open(error));
    CHECK(vault.records().isEmpty());
    CHECK(!other.open(error));
    CHECK(vault.save(record, error));
    const auto id = vault.records().first().id;
    QFile file(path);
    CHECK(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    file.close();
    CHECK(!bytes.isEmpty());
    CHECK(!bytes.contains("fake-test-secret-4782"));
    CHECK(!bytes.contains("fake-test-secret-9031"));
    CHECK(!bytes.contains(record.title.toUtf8()));
    CHECK(Memo::maskedValue("1234 5678", Memo::Mask::Tail) == QStringLiteral("•••• 5678"));
    CHECK(Memo::maskedValue("123", Memo::Mask::Tail) == QStringLiteral("••••••••"));
    CHECK(Memo::maskedValue("hello@example.test", Memo::Mask::Plain) == QStringLiteral("hello@example.test"));

    vault.close();
    CHECK(vault.records().isEmpty());
    CHECK(!vault.remove(id, error));
    CHECK(!vault.open(error, true));
    CHECK(other.open(error));
    CHECK(other.records().size() == 1);
    CHECK(other.records().first().id == id);
    CHECK(other.records().first().credentials == record.credentials);
    auto edited = other.records().first();
    edited.title = "改名";
    CHECK(other.save(edited, error));
    CHECK(other.records().size() == 1);
    CHECK(other.records().first().title == edited.title);
    CHECK(other.remove(id, error));
    other.close();
    CHECK(vault.open(error, true));
    CHECK(vault.records().isEmpty());
    vault.close();

    CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    CHECK(file.write("invalid data") == 12);
    file.close();
    CHECK(!vault.open(error));
    CHECK(!vault.save(record, error));
    CHECK(file.open(QIODevice::ReadOnly));
    CHECK(file.readAll() == "invalid data");
    file.close();

    auto rejectWithoutChanges = [&](QByteArray unsupported) {
        DATA_BLOB input{DWORD(unsupported.size()), reinterpret_cast<BYTE *>(unsupported.data())}, encrypted{};
        CHECK(CryptProtectData(&input, L"Unsupported test data", nullptr, nullptr, nullptr,
                               CRYPTPROTECT_UI_FORBIDDEN, &encrypted));
        const QByteArray original(reinterpret_cast<char *>(encrypted.pbData), encrypted.cbData);
        LocalFree(encrypted.pbData);
        CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        CHECK(file.write(original) == original.size());
        file.close();
        CHECK(!vault.open(error));
        CHECK(!vault.save(record, error));
        CHECK(file.open(QIODevice::ReadOnly));
        CHECK(file.readAll() == original);
        file.close();
    };
    rejectWithoutChanges(R"({"version":1,"records":[]})");
    rejectWithoutChanges(R"({"version":2,"records":[{
        "id":"7a022199-4e8d-40bc-912b-715122678578","type":"account","title":"记录","notes":"",
        "fields":{"unknown":"保留值"},"credentials":[],"updated":"2026-12-08T08:00:00.000Z"
    }]})");
    return 0;
}
