#include "memo/memovault.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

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
    record.fields.insert("password", "fake-test-secret-4782");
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
    CHECK(!bytes.contains(record.title.toUtf8()));
    CHECK(Memo::maskedValue("1234 5678", Memo::Mask::Tail) == QStringLiteral("•••• 5678"));
    CHECK(Memo::maskedValue("123", Memo::Mask::Tail) == QStringLiteral("••••••••"));
    CHECK(Memo::maskedValue("hello@example.test", Memo::Mask::Login) == QStringLiteral("he•••@example.test"));

    vault.close();
    CHECK(vault.records().isEmpty());
    CHECK(!vault.remove(id, error));
    CHECK(other.open(error));
    CHECK(other.records().size() == 1);
    CHECK(other.records().first().id == id);
    CHECK(other.records().first().fields.value("password") == QStringLiteral("fake-test-secret-4782"));
    auto edited = other.records().first();
    edited.title = "改名";
    CHECK(other.save(edited, error));
    CHECK(other.records().size() == 1);
    CHECK(other.records().first().title == edited.title);
    CHECK(other.remove(id, error));
    other.close();
    CHECK(vault.open(error));
    CHECK(vault.records().isEmpty());
    vault.close();

    CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    CHECK(file.write("invalid data") == 12);
    file.close();
    CHECK(!vault.open(error));
    CHECK(!vault.save(record, error));
    CHECK(file.open(QIODevice::ReadOnly));
    CHECK(file.readAll() == "invalid data");
    return 0;
}
