#pragma once
#include <QSqlDatabase>
#include <QList>

namespace lablink {
struct AccountKey {
    QString server, extension;
};

struct CallRecord {
    QString callId, peer, direction, type, result;
    qint64 startedUtcMs = 0;
    int durationSeconds = 0;
};

// Owned by main() on the Qt application thread.
class DatabaseManager {
public:
    DatabaseManager() = default;
    Q_DISABLE_COPY(DatabaseManager)
    ~DatabaseManager();
    bool open(QString& error, QString path = {});
    static QSqlDatabase connection();
    static bool saveCall(const AccountKey&, const CallRecord&, QString& error);
    static QList<CallRecord> calls(const AccountKey&, QString& error);
private:
    bool ownsConnection = false;
};
}
