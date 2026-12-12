#pragma once

#include "aero/icons.h"

#include <KFileItem>
#include <QDir>
#include <QHash>
#include <QStandardPaths>
#include <QUrl>

namespace FolderIcons {

// Use the user's actual XDG locations, including renamed and translated
// directories. Disabled XDG entries often point straight at the home folder.
inline QString specialName(const QUrl &url)
{
    if (!url.isLocalFile())
        return {};
    static const QHash<QUrl, QString> names = [] {
        QHash<QUrl, QString> result;
        const auto add = [&result](QStandardPaths::StandardLocation location, const char *icon) {
            const QString path = QDir::cleanPath(QStandardPaths::writableLocation(location));
            if (QDir::isAbsolutePath(path) && path != QDir::homePath())
                result.insert(QUrl::fromLocalFile(path), QString::fromLatin1(icon));
        };
        add(QStandardPaths::DesktopLocation, "user-desktop");
        add(QStandardPaths::DocumentsLocation, "folder-documents");
        add(QStandardPaths::DownloadLocation, "folder-downloads");
        add(QStandardPaths::MusicLocation, "folder-music");
        add(QStandardPaths::PicturesLocation, "folder-pictures");
        add(QStandardPaths::MoviesLocation, "folder-videos");
        return result;
    }();
    return names.value(url.adjusted(QUrl::StripTrailingSlash));
}

inline QIcon folder(const QUrl &url = {}, const QString &preferred = {})
{
    if (!preferred.isEmpty() && preferred != QLatin1String("folder")
        && preferred != QLatin1String("inode-directory") && preferred != QLatin1String("unknown")) {
        const QIcon icon = QIcon::fromTheme(preferred);
        if (!icon.isNull())
            return icon;
    }
    const QString special = specialName(url);
    if (!special.isEmpty()) {
        const QIcon icon = QIcon::fromTheme(special);
        if (!icon.isNull())
            return icon;
    }
    return Aero::themeIcon({"inode-directory", "folder"});
}

inline QIcon forItem(const KFileItem &item)
{
    return item.isDir() ? folder(item.url(), item.iconName()) : QIcon::fromTheme(item.iconName());
}

} // namespace FolderIcons
