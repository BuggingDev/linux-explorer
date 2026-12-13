#pragma once

#include <QByteArray>
#include <QList>
#include <QPoint>
#include <QString>
#include <QStringList>

class QUrl;

// Everything the window remembers between runs, written on close rather than
// on every change
namespace Settings {

// In View menu order
enum class ViewMode {
    ExtraLargeIcons = 0,
    LargeIcons,
    MediumIcons,
    SmallIcons,
    List,
    Details,
    Tiles,
    Content,
};

int iconSizeFor(ViewMode mode);

QByteArray windowGeometry();
void setWindowGeometry(const QByteArray &state);

QByteArray splitterState();
void setSplitterState(const QByteArray &state);

// Saved as one blob, since restoring order and widths separately would apply a
// width to whichever section sat at that index first
QByteArray headerState();
void setHeaderState(const QByteArray &state);

// How far a window's own corner sits from its frame's, the decoration's size.
// KWin places a window a tab drag carries by its frame, so the point handed to
// it is moved by this: SMOD's, until a drop measures the decoration in use
QPoint tabDragFrameOffset();
void setTabDragFrameOffset(const QPoint &offset);

bool showHiddenFiles();
void setShowHiddenFiles(bool show);

// Win7's hide extensions for known file types, off here by default
bool hideKnownExtensions();
void setHideKnownExtensions(bool hide);

ViewMode defaultViewMode();
void setDefaultViewMode(ViewMode mode);

// Per folder, falling back to the default mode
ViewMode viewModeFor(const QUrl &url);
void setViewModeFor(const QUrl &url, ViewMode mode);

// Typed into the address bar, most recent first, and what F4 drops under it
QStringList recentPaths();
void addRecentPath(const QString &path);

// Typed into the search box, most recent first, feeding its completer
QStringList recentSearches();
void addRecentSearch(const QString &term);

// Win7's default Favorites, the desktop and the downloads, already bookmarked
// in the places file once, so one unpinned is not bookmarked again
QStringList defaultFavoritesAdded();
void setDefaultFavoritesAdded(const QStringList &paths);

// Win7's use check boxes to select items
bool useCheckBoxes();
void setUseCheckBoxes(bool use);

// Folder Options, View, always show menus
bool alwaysShowMenus();
void setAlwaysShowMenus(bool show);

// Folder Options, General, open each folder in its own window
bool browseInNewWindow();
void setBrowseInNewWindow(bool separate);

// Folder Options, View, always show the tab bar; with it off the bar comes
// up only once a second tab is opened, a single folder looking as it did
// on Win7
bool alwaysShowTabs();
void setAlwaysShowTabs(bool show);

// Folder Options, View, folders other programs ask for open as a new tab of the
// window used last, as Windows 11 can be set to, instead of in a window of their own
bool externalFoldersInTabs();
void setExternalFoldersInTabs(bool tabs);

// Folder Options, View, the folder windows and their tabs open at logoff opened
// again at the next logon, off by default as in Windows
bool restoreFolderWindows();
void setRestoreFolderWindows(bool restore);

// Folders included in a library beyond its own XDG folder, by library id
// ("documents", "music", "pictures", "videos"); shown under the library in
// the navigation pane and managed from its context menu
QStringList libraryFolders(const QString &library);
void setLibraryFolders(const QString &library, const QStringList &paths);

// The folder a library saves new files into, where the user promoted one of
// the included folders over the XDG default; empty for the XDG folder
QString libraryDefaultFolder(const QString &library);
void setLibraryDefaultFolder(const QString &library, const QString &path);

// Navigation pane branches left expanded, by url
QList<QUrl> expandedNavFolders();
void setExpandedNavFolders(const QList<QUrl> &urls);

// Folder Options, View, display the full path in the title bar
bool fullPathInTitle();
void setFullPathInTitle(bool show);

// Folder Options, View, show the status bar under the details pane
bool showStatusBar();
void setShowStatusBar(bool show);

// The preview and details panes as the user left them; the details pane
// starts shown, as it always has
bool previewPaneVisible();
void setPreviewPaneVisible(bool show);
bool detailsPaneVisible();
void setDetailsPaneVisible(bool show);

// Defaults Apply to Folders puts on every folder: a sort column (-1 for
// none chosen), its order, and a group column (-1 for none)
int defaultSortColumn();
void setDefaultSortColumn(int column);
int defaultSortOrder();
void setDefaultSortOrder(int order);
int defaultGroupColumn();
void setDefaultGroupColumn(int column);

// Folder Options, General, the folders used most listed in Favorites after the
// pinned ones, as Windows 10 and 11 list them under Quick access
bool showFrequentFolders();
void setShowFrequentFolders(bool show);
bool openOnHome();
void setOpenOnHome(bool on);
bool rememberFiles();
void setRememberFiles(bool on);
QStringList recentFiles();
void rememberFile(const QUrl &url);
void forgetFiles(const QStringList &paths);
void clearHistory();
QStringList favoriteFiles();
void setFavoriteFiles(const QStringList &paths, bool favorite);
QStringList galleryFolders();
void setGalleryFolders(const QStringList &paths);

// Folder Options, General, single click to open an item, applied by the file
// view directly so the desktop's own setting cannot override it
bool singleClickToOpen();
void setSingleClickToOpen(bool single);

// Folder Options, Search, whether Enter looks inside files as well as at their
// names, off by default since without an index it reads every file it passes
bool searchFileContents();
void setSearchFileContents(bool contents);

// Folder Options, Search, include subfolders in search results, and with it
// off Enter filters this folder rather than starting a recursive search
bool searchSubfolders();
void setSearchSubfolders(bool recursive);

// Folder Options, General, Storage Sense: when free space on the home volume
// falls below the threshold, thumbnails and trash items older than the age
// are removed. Off by default; downloads are never touched.
bool storageSenseEnabled();
void setStorageSenseEnabled(bool on);
int storageSenseMinFreeMB();
void setStorageSenseMinFreeMB(int megabytes);
int storageSenseMaxAgeDays();
void setStorageSenseMaxAgeDays(int days);
// Runs one cleanup pass when enabled and space is low; returns a summary
// for the details pane, empty when nothing was removed
QString storageSenseRun();

// Folder Options, View, warn about drives that are connected but not mounted,
// on by default so the notice is not missed the first time it matters
bool notifyUnmountedDrives();
void setNotifyUnmountedDrives(bool notify);

enum class AppMode {
    ExplorerOnly = 0,
    Both,
    ControlPanelOnly,
};

AppMode appMode();
void setAppMode(AppMode mode);

// Folder Options, reset folders
void clearRememberedViewModes();

// Computer needs the difference, its own fallback being Tiles, and the mode
// alone cannot say whether the default applied
bool hasViewModeFor(const QUrl &url);

} // namespace Settings
