#pragma once
#include "database/DatabaseManager.h"
#include <QDir>
#include <QDateTime>
#include <QStandardPaths>
#include <QUuid>

namespace lablink {
// Keep the flat directory layout used by manual transcription. A UUID suffix
// provides an exact join to call_records even when two calls start in one second.
inline QString recordingRoot(const AccountKey& account) {
    auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (root.isEmpty() || account.server.isEmpty() || account.extension.isEmpty()) return {};
    return root + "/recordings/" + account.server + "/" + account.extension;
}
inline QString segmentName(const QString& callId) {
    return QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz-") +
        QUuid::createUuid().toString(QUuid::WithoutBraces).left(8) + "-" + callId;
}
inline QStringList segments(const QString& root, const QString& callId) {
    QStringList paths;
    if (root.isEmpty() || QUuid(callId).isNull()) return paths;
    const QDir account(root);
    for (const auto& entry : account.entryInfoList({"*-" + callId},
             QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot,QDir::Name)) {
        QDir folder(entry.absoluteFilePath());
        if (folder.exists("local.wav") || folder.exists("remote.wav") || folder.exists("transcript.txt"))
            paths.append(entry.absoluteFilePath());
    }
    return paths;
}
}
