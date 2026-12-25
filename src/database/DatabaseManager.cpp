#include "DatabaseManager.h"
#include <QDir>
#include <QStandardPaths>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace lablink {
static const QString connectionName = QStringLiteral("lablink");

DatabaseManager::~DatabaseManager() {
    if (ownsConnection) QSqlDatabase::removeDatabase(connectionName);
}

QSqlDatabase DatabaseManager::connection() {
    return QSqlDatabase::database(connectionName, false);
}

static bool initialize(const QString& path, QString& error) {
    auto db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
    db.setDatabaseName(path);
    if (!db.open()) {
        error = db.lastError().text();
        return false;
    }
    QSqlQuery query(db);
    if (!query.exec("PRAGMA foreign_keys = ON") ||
        !query.exec(R"(
            CREATE TABLE IF NOT EXISTS call_records (
                server TEXT NOT NULL,
                extension TEXT NOT NULL,
                call_id TEXT NOT NULL CHECK(length(trim(call_id)) > 0),
                peer TEXT NOT NULL CHECK(length(trim(peer)) > 0),
                direction TEXT NOT NULL CHECK(direction IN ('incoming','outgoing')),
                call_type TEXT NOT NULL CHECK(call_type IN ('audio','video')),
                result TEXT NOT NULL CHECK(result IN
                    ('answered','missed','rejected','cancelled','busy','failed','timeout')),
                started_utc_ms INTEGER NOT NULL,
                duration_seconds INTEGER NOT NULL CHECK(duration_seconds >= 0),
                PRIMARY KEY(server, extension, call_id)
            )
        )") ||
        !query.exec("CREATE INDEX IF NOT EXISTS calls_by_time ON "
                    "call_records(server, extension, started_utc_ms DESC, call_id)")) {
        error = query.lastError().text();
        return false;
    }
    return true;
}

bool DatabaseManager::open(QString& error, QString path) {
    error.clear();
    if (QSqlDatabase::contains(connectionName)) {
        error = "LabLink database already open";
        return false;
    }
    if (path.isEmpty()) {
        auto dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        if (dir.isEmpty() || !QDir().mkpath(dir)) {
            error = "Cannot create database directory: " + dir;
            return false;
        }
        path = QDir(dir).filePath("lablink.sqlite3");
    }
    ownsConnection = initialize(path, error);
    if (!ownsConnection) QSqlDatabase::removeDatabase(connectionName);
    return ownsConnection;
}

static bool prepare(QSqlQuery& query, const AccountKey& key, const QString& sql, QString& error) {
    error.clear();
    if (key.server.trimmed().isEmpty() || key.extension.trimmed().isEmpty()) {
        error = "Missing server or extension";
        return false;
    }
    if (!query.prepare(sql)) {
        error = query.lastError().text();
        return false;
    }
    query.addBindValue(key.server.trimmed());
    query.addBindValue(key.extension.trimmed());
    return true;
}

bool DatabaseManager::saveCall(const AccountKey& key, const CallRecord& call, QString& error) {
    auto db = connection();
    if (!db.isOpen()) {
        error = "Database unavailable";
        return false;
    }
    QSqlQuery query(db);
    if (!prepare(query, key,
        "INSERT INTO call_records(server,extension,call_id,peer,direction,call_type,result,"
        "started_utc_ms,duration_seconds) VALUES(?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(server,extension,call_id) DO NOTHING", error)) return false;
    query.addBindValue(call.callId);
    query.addBindValue(call.peer);
    query.addBindValue(call.direction);
    query.addBindValue(call.type);
    query.addBindValue(call.result);
    query.addBindValue(call.startedUtcMs);
    query.addBindValue(call.durationSeconds);
    if (query.exec()) return true;
    error = query.lastError().text();
    return false;
}

QList<CallRecord> DatabaseManager::calls(const AccountKey& key, QString& error) {
    auto db = connection();
    if (!db.isOpen()) {
        error = "Database unavailable";
        return {};
    }
    QSqlQuery query(db);
    if (!prepare(query, key,
        "SELECT call_id,peer,direction,call_type,result,started_utc_ms,duration_seconds "
        "FROM call_records WHERE server=? AND extension=? ORDER BY started_utc_ms DESC,call_id",
        error)) return {};
    if (!query.exec()) {
        error = query.lastError().text();
        return {};
    }
    QList<CallRecord> rows;
    while (query.next()) {
        rows.append(CallRecord{query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(), query.value(4).toString(),
            query.value(5).toLongLong(), query.value(6).toInt()});
    }
    if (query.lastError().isValid()) {
        error = query.lastError().text();
        return {};
    }
    return rows;
}
}
