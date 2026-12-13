#include "Gallery.h"
#include "Locations.h"
#include "Settings.h"

#include <QCoreApplication>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

static void check(bool ok, const char *what)
{
    if (!ok)
        qFatal("Failed: %s", what);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    check(dir.isValid(), "temporary directory");
    app.setOrganizationName(QStringLiteral("CollectionsTest"));
    app.setApplicationName(QStringLiteral("Explorer"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());

    const QList<QUrl> expanded{QUrl::fromLocalFile(dir.path()), QUrl::fromLocalFile(dir.filePath("folder"))};
    Settings::setExpandedNavFolders(expanded);
    check(Settings::expandedNavFolders() == expanded, "saved navigation branches");
    check(!Settings::openOnHome(), "Computer remains the default");
    check(Locations::isCollection(Locations::home()) && Locations::isCollection(Locations::gallery())
          && !Locations::isCollection(Locations::computer()), "virtual locations");

    const auto file = QUrl::fromLocalFile(dir.filePath("data.txt"));
    Settings::rememberFile(QUrl(QStringLiteral("smb://server/share/report.txt")));
    check(Settings::recentFiles().isEmpty(), "no remote history");
    for (int i = 0; i < 30; ++i)
        Settings::rememberFile(QUrl::fromLocalFile(dir.filePath(QString::number(i))));
    Settings::rememberFile(file);
    Settings::rememberFile(file);
    check(Settings::recentFiles().size() == 25 && Settings::recentFiles().first() == file.toLocalFile()
          && Settings::recentFiles().count(file.toLocalFile()) == 1, "bounded recent list");
    Settings::forgetFiles({file.toLocalFile()});
    check(!Settings::recentFiles().contains(file.toLocalFile()), "remove recent");
    Settings::setFavoriteFiles({file.toLocalFile(), file.toLocalFile()}, true);
    Settings::addRecentPath(dir.path());
    Settings::addRecentSearch(QStringLiteral("data"));
    Settings::clearHistory();
    check(Settings::recentFiles().isEmpty() && Settings::recentPaths().isEmpty()
          && Settings::recentSearches().isEmpty(), "clear history");
    check(Settings::favoriteFiles() == QStringList{file.toLocalFile()}, "favorites survive clear");
    Settings::setFavoriteFiles({file.toLocalFile()}, false);
    check(Settings::favoriteFiles().isEmpty(), "remove favorite");
    Settings::rememberFile(file);
    Settings::setRememberFiles(false);
    Settings::rememberFile(file);
    check(Settings::recentFiles().isEmpty(), "history disabled");

    check(QDir(dir.path()).mkdir("photos"), "create folder");
    const auto sub = dir.filePath("photos");
    const auto old = dir.filePath("old.JPG");
    const auto recent = dir.filePath("photos/new.png");
    for (const auto &name : {old, recent, dir.filePath("photos/.hidden.jpg"), file.toLocalFile()}) {
        QFile f(name);
        check(f.open(QIODevice::WriteOnly), "create file");
        if (name == old)
            check(f.setFileTime(QDateTime::currentDateTime().addDays(-2),
                                QFile::FileModificationTime), "photo date");
    }
    check(QFile::link(recent, dir.filePath("shortcut.png")), "symlink");
    Settings::setGalleryFolders({dir.path(), sub});
    std::atomic_bool cancel = false;
    const QSet<QString> extensions{"jpg", "png"};
    const auto photos = Gallery::scan(Settings::galleryFolders(), extensions, cancel);
    check(photos.size() == 2 && photos.first().path == recent && photos.last().path == old,
          "gallery order, nested folders, hidden files, symlinks and duplicates");
    cancel.store(true);
    check(Gallery::scan({dir.path()}, extensions, cancel).isEmpty(), "cancel gallery");
    Settings::setGalleryFolders({});
    check(Settings::galleryFolders().isEmpty() && QFile::exists(recent),
          "remove gallery source without deleting pictures");
}
