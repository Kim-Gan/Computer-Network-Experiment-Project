#include "database/DatabaseManager.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QDebug>

using namespace lablink;
#define CHECK(expr) do { if (!(expr)) { qCritical() << __LINE__ << #expr << error; return 1; } } while (false)

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    QString error;
    CHECK(temp.isValid());
    const auto path = temp.filePath("test.sqlite3");
    const AccountKey key{"192.168.1.1", "01001"};
    CallRecord call{"first", "1002", "incoming", "audio", "answered", 1700000000123LL, 30};
    {
        DatabaseManager db;
        CHECK(!db.open(error, temp.path()));
        CHECK(db.open(error, path));
        QSqlQuery chat(DatabaseManager::connection());
        CHECK(chat.exec("CREATE TABLE messages(id INTEGER PRIMARY KEY)"));
        CHECK(DatabaseManager::saveCall(key, call, error));
        CHECK(DatabaseManager::saveCall(key, call, error));
        CHECK(DatabaseManager::calls({"192.168.1.2", "01001"}, error).isEmpty() && error.isEmpty());
        CHECK(DatabaseManager::calls({key.server, "1001"}, error).isEmpty() && error.isEmpty());
        CHECK(!DatabaseManager::saveCall({}, call, error));
        call.callId = "second";
        call.startedUtcMs++;
        call.durationSeconds = -1;
        CHECK(!DatabaseManager::saveCall(key, call, error));
        call.durationSeconds = 0;
        call.result = "missed";
        CHECK(DatabaseManager::saveCall(key, call, error));
    }
    DatabaseManager reopened;
    CHECK(reopened.open(error, path));
    CHECK(DatabaseManager::connection().tables().contains("messages"));
    const auto rows = DatabaseManager::calls(key, error);
    CHECK(rows.size() == 2 && rows.first().result == "missed");
    CHECK(rows.last().peer == "1002" && rows.last().durationSeconds == 30);
    return 0;
}
