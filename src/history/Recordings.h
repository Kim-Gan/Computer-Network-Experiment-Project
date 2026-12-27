#pragma once
#include "database/DatabaseManager.h"
#include <QDir>
#include <QDateTime>
#include <QStandardPaths>
#include <QUuid>
#include <QFile>
#include <QRegularExpression>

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
inline QStringList recordingFiles(bool audio) {
    QStringList files{"summary.json","speech-spans.json","transcript.txt"};
    if (audio) files << "mixed.wav" << "local.wav" << "remote.wav";
    return files;
}

inline bool hasRecordingFiles(const QDir& folder, bool audio=true) {
    for (const auto& name:recordingFiles(audio))
        if (folder.exists(name)) return true;
    return false;
}

// Only remove LabLink-owned files in one direct child of the current account.
// Never recurse into folders or follow links/junctions.
inline bool removeRecordingFiles(const QString& root,const QDir& folder,bool audio) {
    static const QRegularExpression pattern(
        R"(^\d{8}-\d{6}-\d{3}-[a-f0-9]{8}-([a-f0-9-]{36})$)");
    const auto match=pattern.match(folder.dirName());
    if (root.isEmpty() || !match.hasMatch() || QUuid(match.captured(1)).isNull() ||
        QDir(root).filePath(folder.dirName())!=folder.absolutePath()) return false;
    QDir ancestor=folder;
    for (int i=0;i<4;++i) {
        QFileInfo info(ancestor.absolutePath());
        if (!info.isDir() || info.isSymLink() || info.isJunction()) return false;
        if (i<3 && !ancestor.cdUp()) return false;
    }
    QStringList targets;
    for (const auto& name:recordingFiles(audio)) {
        QFileInfo info(folder.filePath(name));
        if (info.isSymLink() || info.isJunction()) return false;
        if (!info.exists()) continue;
        if (!info.isFile()) return false;
        targets << info.absoluteFilePath();
    }
    for (const auto& path:targets)
        if (!QFile::remove(path)) return false;
    if (!hasRecordingFiles(folder)) QDir(root).rmdir(folder.dirName());
    return true;
}

inline QStringList segments(const QString& root, const QString& callId) {
    QStringList paths;
    if (root.isEmpty() || QUuid(callId).isNull()) return paths;
    const QDir account(root);
    for (const auto& entry : account.entryInfoList({"*-" + callId},
             QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot,QDir::Name)) {
        QDir folder(entry.absoluteFilePath());
        if (hasRecordingFiles(folder))
            paths.append(entry.absoluteFilePath());
    }
    return paths;
}
}
