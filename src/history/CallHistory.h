#pragma once
#include "database/DatabaseManager.h"
#include "Recordings.h"
#include <QDateTime>
#include <QElapsedTimer>
#include <QUuid>

namespace lablink {
class CallHistory {
    AccountKey account;
    CallRecord current;
    QElapsedTimer connected;
public:
    QString lastError;
    QString recordingRoot() const { return lablink::recordingRoot(account); }
    QString nextSegment() const {
        const auto root = recordingRoot();
        if (root.isEmpty() || current.callId.isEmpty()) return {};
        return root + "/" + segmentName(current.callId);
    }
    void setAccount(const AccountKey& key) {
        account = key;
        current = {};
        lastError.clear();
    }
    void begin(const QString& peer, bool incoming, bool video) {
        if (!current.callId.isEmpty()) return;
        current = {QUuid::createUuid().toString(QUuid::WithoutBraces),
                   peer.isEmpty() ? QStringLiteral("未知号码") : peer,
                   incoming ? "incoming" : "outgoing", video ? "video" : "audio",
                   {}, QDateTime::currentMSecsSinceEpoch(), 0};
        connected.invalidate();
    }
    void answered() {
        if (!connected.isValid()) connected.start();
    }
    static QString outcome(bool incoming, bool answered, bool cancelled, bool rejected, int code) {
        if (answered) return "answered";
        if (rejected) return "rejected";
        if (incoming) return "missed";
        if (cancelled) return "cancelled";
        if (code==603) return "rejected";
        if (code==486 || code==600) return "busy";
        if (code==408 || code==480) return "timeout";
        return "failed";
    }
    void finish(int code, bool cancelled=false, bool rejected=false, bool failed=false, bool unanswered=false) {
        if (current.callId.isEmpty()) return;
        current.result = outcome(current.direction=="incoming",connected.isValid(),cancelled,rejected,code);
        if (connected.isValid()) current.durationSeconds = int(connected.elapsed()/1000);
        else if (failed) current.result = "failed";
        // The existing missed outcome is disambiguated by direction.
        else if (unanswered && current.direction=="outgoing") current.result = "missed";
        DatabaseManager::saveCall(account,current,lastError);
        current = {};
    }
    QList<CallRecord> records(QString& error) const {
        return DatabaseManager::calls(account,error);
    }
};
}
