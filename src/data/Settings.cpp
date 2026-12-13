#include "Settings.h"

#include <atomic>

#include <QCoreApplication>
#include <QDateTime>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QStringList>
#include <QUrl>

namespace Settings {

namespace {

// How many folders keep a remembered view mode
constexpr int kMaxRememberedFolders = 400;

// About Win7's own list length
constexpr int kMaxRecentPaths = 25;

QString key(const char *name)
{
    return QStringLiteral("View/") + QLatin1String(name);
}

// Constructing a QSettings costs about 22us, and these are read from the sort
// comparator and from every painted cell, so the value is held in memory and
// the setter is the only thing that can move it
struct BoolSetting {
    const char *name;
    bool fallback;
    std::atomic<signed char> cached{-1};

    bool get()
    {
        signed char value = cached.load(std::memory_order_relaxed);
        if (value < 0) {
            value = QSettings().value(key(name), fallback).toBool() ? 1 : 0;
            cached.store(value, std::memory_order_relaxed);
        }
        return value == 1;
    }

    void set(bool on)
    {
        QSettings().setValue(key(name), on);
        cached.store(on ? 1 : 0, std::memory_order_relaxed);
    }
};

BoolSetting s_showHiddenFiles{"ShowHiddenFiles", false};
BoolSetting s_hideKnownExtensions{"HideKnownExtensions", false};
BoolSetting s_useCheckBoxes{"UseCheckBoxes", false};
BoolSetting s_alwaysShowMenus{"AlwaysShowMenus", false};
BoolSetting s_browseInNewWindow{"BrowseInNewWindow", false};
BoolSetting s_singleClickToOpen{"SingleClickToOpen", false};
BoolSetting s_searchFileContents{"SearchFileContents", false};
BoolSetting s_searchSubfolders{"SearchSubfolders", true};
BoolSetting s_storageSense{"StorageSense", false};
BoolSetting s_notifyUnmountedDrives{"NotifyUnmountedDrives", true};
// On by default, and not only for the tabs: with SMOD's titlebar exception
// the strip carries Explorer's own caption buttons, so defaulting this off
// hid those too and left the decoration's stretched stand-ins showing
BoolSetting s_alwaysShowTabs{"AlwaysShowTabs", true};
BoolSetting s_externalFoldersInTabs{"ExternalFoldersInTabs", false};
BoolSetting s_showFrequentFolders{"ShowFrequentFolders", true};
BoolSetting s_openOnHome{"OpenOnHome", false};
BoolSetting s_rememberFiles{"RememberFiles", true};
BoolSetting s_restoreFolderWindows{"RestoreFolderWindows", false};
BoolSetting s_fullPathInTitle{"FullPathInTitle", false};
BoolSetting s_showStatusBar{"ShowStatusBar", false};
BoolSetting s_previewPaneVisible{"PreviewPaneVisible", false};
BoolSetting s_detailsPaneVisible{"DetailsPaneVisible", true};

// QSettings treats a slash as a group separator, so paths are percent encoded
QString folderKey(const QUrl &url)
{
    return QString::fromLatin1(url.toEncoded().toPercentEncoding());
}

int clampMode(int raw)
{
    if (raw < int(ViewMode::ExtraLargeIcons) || raw > int(ViewMode::Content))
        return int(ViewMode::Details);
    return raw;
}

} // namespace

int iconSizeFor(ViewMode mode)
{
    switch (mode) {
    case ViewMode::ExtraLargeIcons: return 256;
    case ViewMode::LargeIcons:      return 96;
    case ViewMode::MediumIcons:     return 48;
    case ViewMode::SmallIcons:      return 16;
    case ViewMode::Tiles:           return 48;
    case ViewMode::Content:         return 32;
    case ViewMode::List:
    case ViewMode::Details:
    default:                        return 16;
    }
}

QByteArray windowGeometry()
{
    return QSettings().value(key("WindowGeometry")).toByteArray();
}

void setWindowGeometry(const QByteArray &state)
{
    QSettings().setValue(key("WindowGeometry"), state);
}

QByteArray splitterState()
{
    return QSettings().value(key("SplitterState")).toByteArray();
}

void setSplitterState(const QByteArray &state)
{
    QSettings().setValue(key("SplitterState"), state);
}

QByteArray headerState()
{
    return QSettings().value(key("HeaderState")).toByteArray();
}

void setHeaderState(const QByteArray &state)
{
    QSettings().setValue(key("HeaderState"), state);
}

QPoint tabDragFrameOffset()
{
    // SMOD's border and caption, as measured on Win7Nux
    return QSettings().value(key("TabDragFrameOffset"), QPoint(8, 30)).toPoint();
}

void setTabDragFrameOffset(const QPoint &offset)
{
    QSettings().setValue(key("TabDragFrameOffset"), offset);
}

bool showHiddenFiles()
{
    return s_showHiddenFiles.get();
}

void setShowHiddenFiles(bool show)
{
    s_showHiddenFiles.set(show);
}

bool hideKnownExtensions()
{
    return s_hideKnownExtensions.get();
}

void setHideKnownExtensions(bool hide)
{
    s_hideKnownExtensions.set(hide);
}

bool useCheckBoxes()
{
    return s_useCheckBoxes.get();
}

void setUseCheckBoxes(bool use)
{
    s_useCheckBoxes.set(use);
}

bool alwaysShowMenus()
{
    return s_alwaysShowMenus.get();
}

void setAlwaysShowMenus(bool show)
{
    s_alwaysShowMenus.set(show);
}

bool browseInNewWindow()
{
    return s_browseInNewWindow.get();
}

void setBrowseInNewWindow(bool separate)
{
    s_browseInNewWindow.set(separate);
}

bool alwaysShowTabs()
{
    return s_alwaysShowTabs.get();
}

void setAlwaysShowTabs(bool show)
{
    s_alwaysShowTabs.set(show);
}

bool externalFoldersInTabs()
{
    return s_externalFoldersInTabs.get();
}

void setExternalFoldersInTabs(bool tabs)
{
    s_externalFoldersInTabs.set(tabs);
}

bool restoreFolderWindows()
{
    return s_restoreFolderWindows.get();
}

void setRestoreFolderWindows(bool restore)
{
    s_restoreFolderWindows.set(restore);
}

bool showFrequentFolders()
{
    return s_showFrequentFolders.get();
}

void setShowFrequentFolders(bool show)
{
    s_showFrequentFolders.set(show);
}

bool openOnHome() { return s_openOnHome.get(); }
void setOpenOnHome(bool on) { s_openOnHome.set(on); }
bool rememberFiles() { return s_rememberFiles.get(); }

void setRememberFiles(bool on)
{
    s_rememberFiles.set(on);
    if (!on)
        QSettings().remove(key("RecentFiles"));
}

QStringList recentFiles()
{
    return QSettings().value(key("RecentFiles")).toStringList();
}

void rememberFile(const QUrl &url)
{
    if (!rememberFiles() || !url.isLocalFile())
        return;
    const QString path = QDir::cleanPath(url.toLocalFile());
    QStringList paths = recentFiles();
    if (paths.value(0) == path)
        return;
    paths.removeAll(path);
    paths.prepend(path);
    QSettings().setValue(key("RecentFiles"), paths.mid(0, kMaxRecentPaths));
}

void forgetFiles(const QStringList &paths)
{
    QStringList recent = recentFiles();
    for (const QString &path : paths)
        recent.removeAll(path);
    QSettings().setValue(key("RecentFiles"), recent);
}

void clearHistory()
{
    QSettings settings;
    for (const char *name : {"RecentFiles", "RecentPaths", "RecentSearches"})
        settings.remove(key(name));
}

QStringList favoriteFiles()
{
    return QSettings().value(key("FavoriteFiles")).toStringList();
}

void setFavoriteFiles(const QStringList &paths, bool favorite)
{
    QStringList files = favoriteFiles();
    for (const QString &path : paths) {
        files.removeAll(path);
        if (favorite)
            files.append(path);
    }
    QSettings().setValue(key("FavoriteFiles"), files);
}

QStringList galleryFolders()
{
    QSettings settings;
    if (settings.contains(key("GalleryFolders")))
        return settings.value(key("GalleryFolders")).toStringList();
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    // A disabled XDG pictures directory may resolve to the entire home directory.
    if (pictures.isEmpty() || QDir(pictures) == QDir::home())
        return {};
    return {pictures};
}

void setGalleryFolders(const QStringList &paths)
{
    QSettings().setValue(key("GalleryFolders"), paths);
}

bool singleClickToOpen()
{
    return s_singleClickToOpen.get();
}

void setSingleClickToOpen(bool single)
{
    s_singleClickToOpen.set(single);
}

bool searchFileContents()
{
    return s_searchFileContents.get();
}

void setSearchFileContents(bool contents)
{
    s_searchFileContents.set(contents);
}

bool searchSubfolders()
{
    return s_searchSubfolders.get();
}

void setSearchSubfolders(bool recursive)
{
    s_searchSubfolders.set(recursive);
}

bool storageSenseEnabled()
{
    return s_storageSense.get();
}

void setStorageSenseEnabled(bool on)
{
    s_storageSense.set(on);
}

int storageSenseMinFreeMB()
{
    return qBound(128, QSettings().value(key("StorageSenseMinFreeMB"), 1024).toInt(), 1024 * 1024);
}

void setStorageSenseMinFreeMB(int megabytes)
{
    QSettings().setValue(key("StorageSenseMinFreeMB"), qBound(128, megabytes, 1024 * 1024));
}

int storageSenseMaxAgeDays()
{
    return qBound(1, QSettings().value(key("StorageSenseMaxAgeDays"), 30).toInt(), 3650);
}

void setStorageSenseMaxAgeDays(int days)
{
    QSettings().setValue(key("StorageSenseMaxAgeDays"), qBound(1, days, 3650));
}

QString storageSenseRun()
{
    if (!s_storageSense.get())
        return {};
    const QString home = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    const QStorageInfo info(home);
    if (!info.isValid() || info.bytesFree() >= qint64(storageSenseMinFreeMB()) * 1024 * 1024)
        return {};

    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-storageSenseMaxAgeDays());
    qint64 freed = 0;
    int removed = 0;

    // The generic cache: thumbnails of every application live there, not in
    // this application's own cache directory
    const QString thumbs = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
        + QStringLiteral("/thumbnails");
    QDirIterator it(thumbs, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QFileInfo file(path);
        if (file.lastModified() < cutoff && QFile::remove(path)) {
            removed++;
            freed += file.size();
        }
    }

    const QString trashRoot = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/Trash");
    const QDir trashDir(trashRoot + QStringLiteral("/files"));
    const auto sizeOf = [](const QFileInfo &file) {
        if (!file.isDir())
            return file.size();
        qint64 total = 0;
        QDirIterator walk(file.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories);
        while (walk.hasNext())
            total += QFileInfo(walk.next()).size();
        return total;
    };
    for (const QFileInfo &entry : trashDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
        // A trashed item's own mtime is when it was made, not deleted; the
        // trash info file carries the deletion date.
        QDateTime deleted = entry.lastModified();
        const QString infoPath = trashRoot + QStringLiteral("/info/") + entry.fileName() + QStringLiteral(".trashinfo");
        QFile infoFile(infoPath);
        if (infoFile.open(QIODevice::ReadOnly)) {
            const QStringList lines = QString::fromUtf8(infoFile.readAll()).split(QLatin1Char('\n'));
            for (const QString &line : lines) {
                if (line.startsWith(QLatin1String("DeletionDate="))) {
                    const QDateTime parsed = QDateTime::fromString(line.mid(13).trimmed(), Qt::ISODate);
                    if (parsed.isValid())
                        deleted = parsed;
                }
            }
        }
        if (deleted >= cutoff)
            continue;
        const qint64 size = sizeOf(entry);
        const bool gone = entry.isDir() ? QDir(entry.absoluteFilePath()).removeRecursively()
                                        : QFile::remove(entry.absoluteFilePath());
        if (gone) {
            QFile::remove(infoPath);
            removed++;
            freed += size;
        }
    }

    if (!removed)
        return {};
    return QCoreApplication::translate("Settings", "Storage Sense freed %1 MB (%2 old items).")
        .arg(freed / (1024 * 1024))
        .arg(removed);
}

bool notifyUnmountedDrives()
{
    return s_notifyUnmountedDrives.get();
}

void setNotifyUnmountedDrives(bool notify)
{
    s_notifyUnmountedDrives.set(notify);
}

AppMode appMode()
{
    const int stored = QSettings().value(key("AppMode"), int(AppMode::Both)).toInt();

    if (stored < int (AppMode::ExplorerOnly))
        return AppMode::Both;
    if (stored > int(AppMode::ControlPanelOnly))
        return AppMode::Both;
    return AppMode(stored);
}

void setAppMode (AppMode mode)
{
    QSettings().setValue(key("AppMode"), int(mode));
}

void clearRememberedViewModes()
{
    QSettings s;
    // The whole group, since removing the keys alone would leave it behind
    s.remove(QStringLiteral("FolderViews"));
}

QStringList recentPaths()
{
    return QSettings().value(key("RecentPaths")).toStringList();
}

void addRecentPath(const QString &path)
{
    if (path.isEmpty())
        return;

    QStringList paths = recentPaths();
    // Retyping a path moves it to the top rather than adding a duplicate
    paths.removeAll(path);
    paths.prepend(path);
    while (paths.size() > kMaxRecentPaths)
        paths.removeLast();
    QSettings().setValue(key("RecentPaths"), paths);
}

QStringList recentSearches()
{
    return QSettings().value(key("RecentSearches")).toStringList();
}

void addRecentSearch(const QString &term)
{
    const QString clean = term.simplified();
    if (clean.isEmpty())
        return;

    QStringList searches = recentSearches();
    searches.removeAll(clean);
    searches.prepend(clean);
    while (searches.size() > kMaxRecentPaths)
        searches.removeLast();
    QSettings().setValue(key("RecentSearches"), searches);
}

bool fullPathInTitle() { return s_fullPathInTitle.get(); }
void setFullPathInTitle(bool show) { s_fullPathInTitle.set(show); }

bool showStatusBar() { return s_showStatusBar.get(); }
void setShowStatusBar(bool show) { s_showStatusBar.set(show); }

bool previewPaneVisible() { return s_previewPaneVisible.get(); }
void setPreviewPaneVisible(bool show) { s_previewPaneVisible.set(show); }

bool detailsPaneVisible() { return s_detailsPaneVisible.get(); }
void setDetailsPaneVisible(bool show) { s_detailsPaneVisible.set(show); }

QList<QUrl> expandedNavFolders()
{
    QList<QUrl> urls;
    for (const QString &text : QSettings().value(key("ExpandedNavFolders")).toStringList())
        urls.append(QUrl(text));
    return urls;
}

void setExpandedNavFolders(const QList<QUrl> &urls)
{
    QStringList texts;
    texts.reserve(urls.size());
    for (const QUrl &url : urls)
        texts.append(url.toString());
    QSettings().setValue(key("ExpandedNavFolders"), texts);
}

QString libraryDefaultFolder(const QString &library)
{
    QSettings s;
    s.beginGroup(QStringLiteral("Libraries"));
    const QString path = s.value(library + QLatin1String("Default")).toString();
    s.endGroup();
    return path;
}

void setLibraryDefaultFolder(const QString &library, const QString &path)
{
    QSettings s;
    s.beginGroup(QStringLiteral("Libraries"));
    const QString name = library + QLatin1String("Default");
    if (path.isEmpty())
        s.remove(name);
    else
        s.setValue(name, path);
    s.endGroup();
}

int defaultSortColumn()
{
    return QSettings().value(key("DefaultSortColumn"), -1).toInt();
}

void setDefaultSortColumn(int column)
{
    QSettings().setValue(key("DefaultSortColumn"), column);
}

int defaultSortOrder()
{
    return QSettings().value(key("DefaultSortOrder"), 0).toInt();
}

void setDefaultSortOrder(int order)
{
    QSettings().setValue(key("DefaultSortOrder"), order);
}

int defaultGroupColumn()
{
    return QSettings().value(key("DefaultGroupColumn"), -1).toInt();
}

void setDefaultGroupColumn(int column)
{
    QSettings().setValue(key("DefaultGroupColumn"), column);
}

QStringList libraryFolders(const QString &library)
{
    QSettings s;
    s.beginGroup(QStringLiteral("Libraries"));
    const QStringList paths = s.value(library).toStringList();
    s.endGroup();
    return paths;
}

void setLibraryFolders(const QString &library, const QStringList &paths)
{
    QSettings s;
    s.beginGroup(QStringLiteral("Libraries"));
    if (paths.isEmpty())
        s.remove(library);
    else
        s.setValue(library, paths);
    s.endGroup();
}

QStringList defaultFavoritesAdded()
{
    return QSettings().value(key("DefaultFavoritesAdded")).toStringList();
}

void setDefaultFavoritesAdded(const QStringList &paths)
{
    QSettings().setValue(key("DefaultFavoritesAdded"), paths);
}

ViewMode defaultViewMode()
{
    const int stored = QSettings().value(key("DefaultMode"), int(ViewMode::Details)).toInt();
    return ViewMode(clampMode(stored));
}

void setDefaultViewMode(ViewMode mode)
{
    QSettings().setValue(key("DefaultMode"), int(mode));
}

ViewMode viewModeFor(const QUrl &url)
{
    if (!url.isValid())
        return defaultViewMode();

    QSettings s;
    s.beginGroup(QStringLiteral("FolderViews"));
    const QVariant stored = s.value(folderKey(url));
    s.endGroup();

    if (!stored.isValid())
        return defaultViewMode();
    return ViewMode(clampMode(stored.toInt()));
}

bool hasViewModeFor(const QUrl &url)
{
    if (!url.isValid())
        return false;

    QSettings s;
    s.beginGroup(QStringLiteral("FolderViews"));
    const bool stored = s.value(folderKey(url)).isValid();
    s.endGroup();
    return stored;
}

void setViewModeFor(const QUrl &url, ViewMode mode)
{
    if (!url.isValid())
        return;

    QSettings s;
    s.beginGroup(QStringLiteral("FolderViews"));

    // QSettings has no insertion order and so nothing to evict by age, and
    // dropping an arbitrary quarter keeps this to one sweep per hundred folders
    const QStringList existing = s.childKeys();
    const QString entry = folderKey(url);
    const bool full = existing.size() >= kMaxRememberedFolders;
    if (full && !existing.contains(entry)) {
        const int toRemove = existing.size() / 4;
        for (int i = 0; i < toRemove; ++i)
            s.remove(existing.at(i));
    }

    s.setValue(entry, int(mode));
    s.endGroup();
}

} // namespace Settings
