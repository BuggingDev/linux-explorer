#pragma once

#include <QHash>
#include <QPersistentModelIndex>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QWidget>

class KDirWatch;
class KFilePlacesModel;
class QDropEvent;
class QModelIndex;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

// The left hand pane, grouped as Win7 groups it into favorites, libraries,
// computer and network
//
// Favorites holds the pinned folders, which are the desktop's places and so
// show in file dialogs too, followed by the folders used most, which come and
// go on their own as in Windows 10 and 11's Quick access. A pin on the right of
// a row, Windows 7's jump list pin, pins or unpins it
//
// The entries come from the places model, whose own grouping supplies the
// headings, and favorites against libraries is the one split it cannot express,
// so the standard user directories are matched by path
class NavigationPane : public QWidget {
    Q_OBJECT

public:
    void setShowHiddenFiles(bool show);
    explicit NavigationPane(QWidget *parent = nullptr);
    ~NavigationPane() override;

    // Shared with the address bar, which resolves its icon from these entries
    KFilePlacesModel *placesModel() const;

    // Follows navigation that started elsewhere without reporting it back, and
    // the tree is never opened up to it, the highlight landing on the deepest
    // row already on show that leads to the folder
    void setCurrentUrl(const QUrl &url);

    // The row holding the keyboard, for the window's file commands there
    QUrl selectedUrl() const;
    void revealFolder(const QUrl &folder);

    // Keeps expanded folders open, the model repopulating on every plug
    void refresh();
    void pinFolder(const QUrl &url);
    bool isPinned(const QUrl &url) const;
    static bool canPinFolder(const QUrl &url);
    void unpinFolder(const QUrl &url);
    QList<QUrl> quickAccessFolders() const;

Q_SIGNALS:
    void quickAccessChanged();
    void urlActivated(const QUrl &url);
    void newWindowRequested(const QUrl &url);

    // A middle click, or the menu's Open in new tab, as in Windows 11: behind
    // the current tab, or brought forward for Shift and the middle button
    void newTabRequested(const QUrl &url, bool activate);

    // From the recycle bin's context menu, the window owning the confirmation
    void emptyTrashRequested();

    // From the computer heading's context menu
    void connectDrivesRequested();

    // From the network heading's context menu
    void mapDriveRequested();

    // Alt+Enter or Alt+double-click on the Computer row, whose properties
    // are the system's
    void systemPropertiesRequested();

    // The event is still live and must be used before returning
    void dropped(QDropEvent *event, const QUrl &destination);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuild();

    // What the tree is built from, so a data change that moved none of it can
    // be ignored rather than clearing the tree and rescanning every open branch
    QStringList placesSignature() const;

    QTreeWidgetItem *addGroup(const QString &title, const QIcon &icon, const QUrl &url = {});
    void addEntry(QTreeWidgetItem *group, const QModelIndex &placeIndex);

    // A folder with no bookmark behind it, such as a library the places model
    // does not list
    void addFolderEntry(QTreeWidgetItem *group, const QUrl &url, const QString &name,
                        const QIcon &icon);

    // A folder used often, after the pinned ones
    void addFrequentEntry(QTreeWidgetItem *group, const QUrl &url);

    // Pinning or unpinning a row, from its pin or its menu
    void togglePin(QTreeWidgetItem *item);
    QTreeWidgetItem *pinnedItem(const QUrl &url) const;

    // The pin's place on the row, in the tree's viewport
    QRect pinRect(QTreeWidgetItem *item) const;
    bool hasPin(QTreeWidgetItem *item) const;

    // A placeholder child makes the triangle appear without reading the
    // subfolders, since scanning up front would stall on an unresponsive mount
    void addPlaceholderIfExpandable(QTreeWidgetItem *item, const QUrl &url);
    void populateChildren(QTreeWidgetItem *item);

    // Scans run off the main thread, so the item may be gone by the time one
    // lands
    void applyChildren(const QUrl &url, const QList<QUrl> &children);

    // Called again whenever what is on show can change
    void syncHighlight();

    // Writes the expanded branches to Settings, debounced so a rebuild's
    // storm of expand signals is one write
    void scheduleExpandedSave();
    void saveExpanded();

    // The folder's own row if on show, otherwise the deepest visible one
    // containing it, and nothing at all if none leads to it
    QTreeWidgetItem *highlightTarget(const QUrl &target, bool visibleOnly = true) const;
    void continueReveal();
    bool handleTreeKey(QKeyEvent *key);

    void showContextMenu(const QPoint &pos);
    void showItemProperties(QTreeWidgetItem *item);

    // The library dialog behind a Libraries row: the folders the library
    // includes, the primary one first and not removable from here
    void showLibraryProperties(const QString &libraryId, const QString &primaryDir);
    QTreeWidgetItem *itemForUrl(const QUrl &url) const;
    QUrl urlForItem(QTreeWidgetItem *item) const;

    KFilePlacesModel *m_places = nullptr;
    QTreeWidget      *m_tree = nullptr;

    // Rebuilt with the tree, and null whenever the tree has no such heading
    QTreeWidgetItem *m_favorites = nullptr;

    // A pin or property gesture must not activate the row on release.
    bool m_skipRowClick = false;

    // The row whose pin the pointer is on, which the delegate draws lit
    QPersistentModelIndex m_hotPin;

    // Watches every expanded folder, so changes made elsewhere show up here,
    // tracked so a rebuild can drop the ones its tree no longer has rows for
    KDirWatch *m_watch = nullptr;
    QSet<QString> m_watched;

    QStringList m_placesSignature;

    // So the highlight survives a rebuild
    QUrl m_currentUrl;
    QUrl m_revealTarget;

    // Reopened after a rebuild, and kept across runs in Settings
    QSet<QUrl> m_expanded;
    QSet<QUrl> m_savedExpanded;
    bool m_showHidden = false;
    QTimer *m_expandSaveTimer = nullptr;

    // Scans in flight, so reexpanding a folder starts no duplicate
    QSet<QUrl> m_scanning;
};
