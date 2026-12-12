#pragma once

#include <QDateTime>
#include <QDirIterator>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <atomic>

namespace Gallery {

struct Photo {
    QString path;
    QDateTime modified;
};

inline QList<Photo> scan(const QStringList &folders, const QSet<QString> &extensions,
                         const std::atomic_bool &cancelled)
{
    QList<Photo> photos;
    QSet<QString> seen;
    for (const QString &folder : folders) {
        if (folder.isEmpty() || cancelled.load())
            break;
        QDirIterator it(folder, QDir::Files | QDir::Readable | QDir::NoSymLinks,
                        QDirIterator::Subdirectories);
        while (!cancelled.load() && it.hasNext()) {
            const QFileInfo info = it.nextFileInfo();
            if (!extensions.contains(info.suffix().toLower()) || seen.contains(info.filePath()))
                continue;
            seen.insert(info.filePath());
            photos.append({info.filePath(), info.lastModified()});
        }
    }
    if (cancelled.load())
        return {};
    std::sort(photos.begin(), photos.end(), [](const Photo &a, const Photo &b) {
        if (a.modified != b.modified)
            return a.modified > b.modified;
        return a.path < b.path;
    });
    return photos;
}

} // namespace Gallery
