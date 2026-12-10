#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QUuid>

#include <memory>

class QLockFile;

namespace Memo
{
enum class Type { Account, Identity, Bank, Member };
enum class Mask { Plain, Hidden, Tail };

struct Field
{
    const char *key;
    QString label;
    Mask mask = Mask::Plain;
};

struct Template
{
    const char *key;
    QString label;
    QList<Field> fields;
};

const Template &recordTemplate(Type type);
QString maskedValue(const QString &value, Mask mask);

struct Credential
{
    QString login, password;
    bool operator==(const Credential &other) const { return login == other.login && password == other.password; }
};

struct Record
{
    QUuid id;
    Type type = Type::Account;
    QString title, notes;
    QHash<QString, QString> fields;
    QList<Credential> credentials;
    QDateTime updated;
};

class Vault
{
  public:
    explicit Vault(QString path);
    ~Vault();

    bool open(QString &error, bool emptyOnly = false);
    void close();
    const QList<Record> &records() const { return items; }
    bool save(Record record, QString &error);
    bool remove(const QUuid &id, QString &error);

  private:
    bool commit(QList<Record> replacement, QString &error);
    QString path;
    std::unique_ptr<QLockFile> sessionLock;
    QList<Record> items;
};
}
