#pragma once

#include <QDir>

inline QString snapshotItemPath(const QString &volume, const QString &item, int number)
{
    if (!QDir::isAbsolutePath(volume) || !QDir::isAbsolutePath(item) || number <= 0)
        return {};
    const QDir root(QDir::cleanPath(volume));
    const QString relative = root.relativeFilePath(QDir::cleanPath(item));
    if (relative == ".." || relative.startsWith("../") || QDir::isAbsolutePath(relative))
        return {};
    const QDir snapshot(root.filePath(QStringLiteral(".snapshots/%1/snapshot").arg(number)));
    return QDir::cleanPath(snapshot.filePath(relative));
}
