#include "ContactRepository.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>

namespace lablink {
static const QList<Contact> examples{
    {"1002","林晓","网络通信组"}, {"1003","陈宇航","智能计算组"},
    {"1004","周宁","网络通信组"}, {"1005","苏雨桐","多媒体组"},
    {"1006","何川","智能计算组"}
};

static bool initialize(QSqlDatabase db, const QString& server, QString& error) {
    QSqlQuery q(db);
    if (!q.exec(R"(CREATE TABLE IF NOT EXISTS contacts(
            server TEXT NOT NULL, number TEXT NOT NULL, name TEXT NOT NULL,
            research_group TEXT NOT NULL, PRIMARY KEY(server,number)))") ||
        !q.exec(R"(CREATE TABLE IF NOT EXISTS favorites(
            server TEXT NOT NULL, extension TEXT NOT NULL, number TEXT NOT NULL,
            PRIMARY KEY(server,extension,number),
            FOREIGN KEY(server,number) REFERENCES contacts(server,number) ON DELETE CASCADE))") ||
        !q.prepare("SELECT 1 FROM contacts WHERE server=? LIMIT 1")) {
        error = q.lastError().text();
        return false;
    }
    q.addBindValue(server);
    if (!q.exec()) { error = q.lastError().text(); return false; }
    const bool existing = q.next();
    q.finish();
    if (existing) {
        // Only extend the original five-member sample directory.
        q.prepare("SELECT number,name FROM contacts WHERE server=? ORDER BY number");
        q.addBindValue(server);
        if (!q.exec()) { error=q.lastError().text(); return false; }
        for (const auto& c : examples)
            if (!q.next() || q.value(0)!=c.number || q.value(1)!=c.name) return true;
        if (q.next()) return true;
        q.finish();
    }
    if (!db.transaction()) { error = db.lastError().text(); return false; }
    if (!q.prepare("INSERT INTO contacts(server,number,name,research_group) VALUES(?,?,?,?)")) {
        error = q.lastError().text();
        db.rollback();
        return false;
    }
    auto seed = existing ? QList<Contact>{} : examples;
    seed.append(Contact{"1001","成员 1001","网络通信组"});
    for (const auto& c : seed) {
        q.bindValue(0,server);
        q.bindValue(1,c.number);
        q.bindValue(2,c.name);
        q.bindValue(3,c.group);
        if (!q.exec()) {
            error = q.lastError().text();
            db.rollback();
            return false;
        }
    }
    if (db.commit()) return true;
    error = db.lastError().text();
    db.rollback();
    return false;
}

QList<Contact> ContactRepository::load(const AccountKey& key, QString& error) {
    error.clear();
    account = {};
    auto db = DatabaseManager::connection();
    if (!db.isOpen() || key.server.isEmpty() || key.extension.isEmpty()) {
        error = "数据库或账号不可用";
        return examples;
    }
    if (!initialize(db,key.server,error)) return examples;
    QSqlQuery q(db);
    q.prepare(R"(SELECT c.number,c.name,c.research_group,f.number IS NOT NULL
        FROM contacts c LEFT JOIN favorites f
        ON c.server=f.server AND c.number=f.number AND f.extension=?
        WHERE c.server=? AND c.number<>? ORDER BY c.number)");
    q.addBindValue(key.extension);
    q.addBindValue(key.server);
    q.addBindValue(key.extension);
    if (!q.exec()) { error = q.lastError().text(); return examples; }
    QList<Contact> contacts;
    while (q.next())
        contacts.append(Contact{q.value(0).toString(),q.value(1).toString(),
                                q.value(2).toString(),q.value(3).toBool()});
    if (q.lastError().isValid()) { error = q.lastError().text(); return examples; }
    account = key;
    return contacts;
}

bool ContactRepository::setFavorite(const QString& number, bool enabled, QString& error) {
    error.clear();
    auto db = DatabaseManager::connection();
    if (!db.isOpen() || account.extension.isEmpty()) {
        error = "通讯录不可用";
        return false;
    }
    QSqlQuery q(db);
    q.prepare(enabled ? "INSERT INTO favorites(server,extension,number) VALUES(?,?,?) ON CONFLICT DO NOTHING"
                      : "DELETE FROM favorites WHERE server=? AND extension=? AND number=?");
    q.addBindValue(account.server);
    q.addBindValue(account.extension);
    q.addBindValue(number);
    if (q.exec()) return true;
    error = q.lastError().text();
    return false;
}
}
