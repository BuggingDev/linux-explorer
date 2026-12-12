#pragma once

#include "OptionsDialog.h"
#include "SearchQuery.h"
#include "Settings.h"
#include "ViewPosition.h"

#include <QDBusAbstractAdaptor>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QMainWindow>
#include <QPointer>
#include <QSoundEffect>
#include <QUrl>
#include <QVariantMap>

#include <functional>
#include <optional>

#include <KFileItem>

class ComputerModel;
class ComputerView;
class CollectionView;
class DetailsPane;
class DirectoryModel;
class FileView;
class KFileItemActions;
class KJob;
class KNewFileMenu;
class KMessageWidget;
class NavigationPane;
class PreviewPane;
class TabStrip;
class QAction;
class QActionGroup;
class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class QMenu;
class QMimeData;
class QMouseEvent;
class QSplitter;
class QStackedWidget;
class QTimer;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPropertyAnimation;
class QStringListModel;
class QModelIndex;
class QPoint;
class QPushButton;
class QWidget;

namespace ControlPanel {
class View;
}

// Answers a KWin scripting probe sent when a torn-off tab is let go, reporting
// where the dragging window stands in the compositor's coordinates: a
// Wayland client is never told that itself, and the cursor position a
// drag in progress leaves behind is relative to the dragging window
class DropAnchorAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.explorer.DropAnchor")

public:
    explicit DropAnchorAdaptor(QObject *parent);

public Q_SLOTS:
    void report(const QString &token, const QString &xy);
};

// The Explorer window
//
// The crumb trail is built by hand out of labels rather than with KDE's own
// navigator, whose rendering is not reachable from a stylesheet, and dropping
// that means dropping its history too, hence the stack below
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const QUrl &startUrl, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Reuses a window already showing the folder rather than duplicating it,
    // and without the caller's startup token it is raised but not focused
    static MainWindow *openWindow(const QUrl &folder,
                                  const QList<QUrl> &selection = {},
                                  const QString &startupId = QString());

    static int openWindowCount();

    // Folder Options' Restore previous folder windows at logon: the windows
    // and tabs the last session left open, each opened again. Returns how many
    static int restoreSession();

    // Every open window, its tabs and its size, as the session file keeps them
    static QJsonArray sessionSnapshot();

    // The folder of the window the user is in, or left a moment ago, and the
    // items selected there, as local paths under "folder" and "selected".
    // Empty when no Explorer window had the focus, so a launcher that takes the
    // focus as it opens over Explorer can still act on the folder in view
    static QVariantMap activeFolder();

    // A reveal request usually arrives while the folder is still being read
    void selectOnArrival(const QList<QUrl> &urls);

    // The tab showing the folder, the selected one first, or -1 for none
    int tabShowing(const QUrl &url) const;

    // Brings the tab forward, putting away the state of the one it replaces
    void switchToTab(int index);

    // A folder in a new tab, left behind the current one unless activated, as
    // Windows opens a middle clicked folder
    void openInNewTab(const QUrl &url, bool activate);

    // Separates the browser windows from every dialog, so a decoration theme's
    // exception can name one without catching the other
    void setVisible(bool visible) override;

protected:
    // Watches the whole application, so the mouse side buttons work wherever
    // the pointer is
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;


    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    bool handleItemMouse(QObject *watched, QMouseEvent *mouse);
    // The release of a consumed press is swallowed here; the timestamp
    // keeps a release from an abandoned gesture from matching a stale slot
    QPointer<QWidget> m_skipItemRelease;
    qint64 m_skipItemReleaseAt = 0;
    // A double click is two single clicks to a crumb, so the second of a
    // pair of modifier clicks on the same crumb does nothing again
    QUrl m_lastCrumbTarget;
    qint64 m_lastCrumbAt = 0;

    void buildActions();
    void buildMenuBar();
    void buildNavigationBar();
    QWidget *buildCommandBar();
    QWidget *buildSearchAgainBar();
    QWidget *buildNotificationBar();
    QWidget *buildBody();

    // The administrator warning outranks the mode notices, which outrank the
    // drives notice
    enum class Notice {
        None,
        Administrator,
        ControlPanelOnly,
        ControlPanelOff,
        UnmountedDrives,
    };
    Notice pendingNotice() const;

    static QString unmountedDrivesNotice(int hidden);

    void updateNotification();
    void setupShortcuts();
    bool handleListKey(QWidget *focus, QKeyEvent *key);
    // File commands with the navigation pane holding the keyboard, where
    // the file view's own scoped actions cannot reach
    bool handleNavKey(QWidget *focus, QKeyEvent *key);
    // With the keyboard zoom keys, so the wheel and Ctrl+Plus agree
    bool handleZoomKey(QWidget *focus, QKeyEvent *key);
    void activateClassicMenu();
    bool m_temporaryMenuBar = false;
    bool m_altPressedAlone = false;

    // One segment of the address bar's trail, such as "Computer" or a folder
    struct Crumb {
        QString label;
        QUrl target;
    };

    // The segments from Computer down to the folder
    QList<Crumb> crumbsFor(const QUrl &url) const;

    // The drive's label and mount point, resolved from the places model so the
    // trail names drives as Computer and the sidebar do
    Crumb driveFor(const QString &path) const;

    void setCrumbTrail(const QUrl &url);
    void fitCrumbTrail();
    void clearPathLayout();

    // Win7 turns the address bar into an editable path field when clicked
    // anywhere that is not a crumb
    void beginPathEdit();
    void submitAddress(bool newTab);
    void openAddress(const QString &text, bool newTab);
    void addPathActions(QMenu &menu, const QUrl &url, bool includeLocal = true);
    void endPathEdit();

    // On all three of Win7's keys, one of which also drops the typed addresses
    void focusPathEdit(bool dropHistory);
    void showPathHistoryMenu();

    // On all three of Win7's search keys
    void focusSearchBox();
    void clearSearch();

    // Around the four stops, the pane, the address bar, the list and the search
    void cyclePanes(bool forward);

    // The subfolders of the crumb to the arrow's left, and the leading icon's
    // arrow lists the places instead
    void showCrumbMenu(QLabel *arrow);

    // Prefers the folder's places entry, so the glyphs match the pane's
    QIcon locationIcon(const QUrl &url) const;

    // Win7's Control Panel has no navigation pane, command bar, details or
    // preview pane, and leaving it puts back whichever of them the user had
    void setControlPanelLayout(bool controlPanel);

    // Placed by hand, the bar sitting behind the crumbs rather than beside them
    void layoutPathProgress();

    void stopPathProgress();

    // The same for a folder that finished listing, running out to full first
    void finishPathProgress();

    // Without touching history, where navigating also records it
    void showLocation(const QUrl &url);
    void navigateTo(const QUrl &url);
    void goBack();
    void visitHistory(int index);
    ViewPosition currentPosition() const;
    void savePosition();
    void restorePosition();
    void goForward();
    void goUp();
    void refresh();

    void pushHistory(const QUrl &url);
    void updateNavButtons();
    void updateWindowTitle();

    // Repaints every folder name, and nothing is read again from disk
    void refreshBranding();
    void updateDetailsPane();

    // Asynchronous, the query blocking for seconds on a dead network mount
    void updateFreeSpace();

    void updateListMessage();

    // In one place, so the command bar, the menus and the context menu cannot
    // disagree about what is enabled
    void updateActionStates();

    // Cached, the caller asking on every selection change
    bool isFolderWritable(const QUrl &folder) const;

    // The command bar's selection dependent buttons
    void buildContextualCommands(QMenu &menu);
    void buildSortMenu(QMenu &menu);

    void activateIndex(const QModelIndex &index);
    void openItems(const QList<KFileItem> &items);

    // Folders and archives only, which is what Win7 offers the command on
    void openInNewWindow(const QList<KFileItem> &items);

    // The same, each in a tab behind the current one, or the first brought
    // forward when activated, as Shift with the middle button does in Windows
    void openInNewTabs(const QList<KFileItem> &items, bool activate = false);
    // The flag decides which of the two menus below is shown
    void showContextMenu(const QPoint &globalPos, bool onItem);
    void showComputerContextMenu(const QUrl &url, const QPoint &globalPos);
    void handleDrop(QDropEvent *event, const QUrl &destination);

    // Win7 keeps these apart, neither being the other with entries greyed out,
    // so they are built separately rather than filtered from one list
    void buildItemContextMenu(QMenu &menu, const QList<KFileItem> &selection);
    void buildFolderContextMenu(QMenu &menu);

    // A desktop shortcut, the user's folders, and any removable drive
    void buildSendToMenu(QMenu *menu);
    void addTransferMenus(QMenu &menu, const QList<QUrl> &sources, bool allowMove);

    // Also called when the listing ends, so a request naming something absent
    // does not leave the window waiting forever
    void applyPendingSelection(bool listingFinished);

    // Renamed items are selected together once all of them are listed under
    // their new names, see selectRenamed() in the .cpp
    void selectRenamed(const QList<QUrl> &urls);
    void selectRenamedIfListed();

    void renameSelection();
    void applyRename(const QUrl &url, const QString &newName);
    void createNewFolder();
    void openNewWindow(const QUrl &url);
    void showMountDialog();
    void showMapDriveDialog();

    // For the Computer view's command bar, saying so when nothing is installed
    void openSystemApplication(const QStringList &desktopNames);

    void showOptionsDialog(OptionsDialog::Tab tab);

    // For a request the mode turned away, the window having gone somewhere
    // else or stayed put
    void showModeNotice();

    void showAboutDialog();

    // Called for every open window, the settings belonging to the application
    void applyOptions();

    // Win7's extract all, defaulting to a folder beside the archive
    void extractSelection();

    // Reopens the current folder through the admin worker, which puts up the
    // desktop's authentication dialog first
    void openAsAdministrator();

    // The same for the folder that refused rather than the one on screen,
    // returning what stopped it or nothing at all on success
    QString openFolderAsAdministrator(const QUrl &folder);

    // The offer to retry as administrator where that could help, and a flat
    // refusal where it could not, anything else going to the details pane
    void reportListingFailure(int error, const QUrl &url);

    // For an elevated view, the plain path rather than the worker's location
    static QString displayPath(const QUrl &url);

    // From the search again strip under the results
    void searchAgain(bool contents, bool wholeMachine);

    void updateSearchAgainBar();

    // A navigation, the results being a real location with their own history
    // entry, so Back returns to the folder
    void startSearch();
    void updateSearchFont();

    // A search worker has already matched the term, including in file contents.
    void applySearchFilters(const SearchQuery &query, const QUrl &location, bool matchName);

    // Shared by the search box and the search-again strip: picks Baloo for
    // a contents search with an index to ask, the walking worker otherwise
    void navigateToSearch(const QString &originalText, const QUrl &folder, bool contents);

    void setViewMode(Settings::ViewMode mode);

    // Scrolling up steps towards the larger icons
    void zoomViewMode(int angleDelta);
    void zoomBySteps(int steps);
    void resetZoom();
    void updateStatusBar();

    // Cached, since one selection change asks four separate handlers for it and
    // a rubber band drag reports a change per mouse move
    QList<KFileItem> selectedItems() const;
    void invalidateSelection();

    QList<QUrl> selectedUrls() const;
    QUrl currentUrl() const;

    // Of whichever page is on show, the drives or the file list
    Settings::ViewMode currentViewMode() const;

    // The current location, or the folder a search was started from
    QUrl operationFolder() const;

    // While the list shows drives its rows are devices rather than files and
    // the location is not a real one, so most file behaviour stands down
    bool isComputerView() const;
    bool isCollectionView() const;
    void ensureCollectionView();
    void reloadCollection();
    static void refreshCollections(const QUrl &location);
    static void noteFile(const QUrl &url);
    bool isTrashView() const;

    // Like Computer the location is not a real one, and the window's file
    // commands stand down while it shows
    bool isControlPanelView() const;

    // What a tab keeps while another one is on show: its own history, which
    // Back and Forward walk, and where it was in its folder
    struct TabState {
        QList<QUrl> history;
        int historyIndex = -1;
        QMap<int, ViewPosition> positions;
    };

    // The selected tab's live state is the window's own history and view, its
    // entry here only filled in as it is left
    void saveCurrentTab();
    TabState currentTabState() const;
    QUrl tabUrl(int index) const;
    int insertTab(int at, const TabState &state, bool activate);

    // Into the window, the way the tab was when it was put away
    void restoreTab(const TabState &state);

    void newTab();
    void closeTab(int index);
    void closeOtherTabs(int index);
    void closeTabsToLeft(int index);
    void closeTabsToRight(int index);
    void reopenClosedTab();
    void reopenClosedTabAt(int index);
    void addClosedTabsMenu(QMenu *parentMenu);
    void duplicateTab(int index);
    void moveTabToNewWindow(int index);

    // The tab taken out into a new window, not shown yet, or null when it is
    // the only one
    MainWindow *detachTab(int index);

    // The tab taken out of this window altogether, for detachTab and for
    // moving it into another window; the caller keeps the window itself
    // meaningful afterwards, this only removes the tab and tidies the rest
    TabState takeTab(int index);

    // One tab into another open window, appended there and brought forward
    // in it; the window's only tab merges the whole window instead
    void moveTabToWindow(int index, MainWindow *target);

    // The other open windows as a submenu, each entry running the given
    // action on that window; shown in the tab menus so merging takes no
    // drag, for a strip too small or a window too far to drag between
    void addOtherWindowsMenu(QMenu &menu, const QString &title,
                             const std::function<void(MainWindow *)> &action);

    // A tab dragged off the strip: its window comes up under the pointer
    // holding the tab where it was held, and follows until the button is let go
    void tearOffTab(int index, const QPoint &grab);

    // What a finished tab drag left behind, decided a turn after it
    // ended: joined elsewhere, escaped from, or let go somewhere to
    // open as a window of its own there
    void finishTearOff(const TabState &state, int originalIndex, bool loneTab,
                       const QPoint &stripOrigin,
                       const std::optional<QPoint> &clientOrigin, const QPoint &grab);

    // Puts a just-shown window where its tab was let go. Wayland clients
    // cannot place themselves, so on KWin this asks the compositor's
    // scripting to set the frame geometry after the map instead
    void placeWindowAtDrop(MainWindow *window, const QPoint &dropPos,
                           const QPoint &grab);

    // This window's client corner in global coordinates, as KWin reports
    // it through a scripting probe answered over D-Bus. A Wayland client
    // is never told where it stands, and the cursor position a drag in
    // progress leaves behind is relative to this window, so a torn-off
    // tab's window can only be put where it was let go with this known.
    // Empty when the compositor will not say
    std::optional<QPoint> globalClientOrigin();

    // Where the pointer stands globally, as KWin reports it a moment
    // after it comes up: the cursor position a drag leaves behind stops
    // following once the pointer leaves this window's surface, so this
    // is the only exact word for where a tab was let go on the desktop
    std::optional<QPoint> globalCursorPos();

    // Carries this window under the pointer until the button comes up, the hot
    // spot, in the window's own coordinates, staying under it. Dropped on
    // another Explorer window's tabs, its tabs join that window
    void followPointer(QWidget *dragSource, const QPoint &hotSpot);

    // The window a tab drag carries, from its data, or null for any other drag
    static MainWindow *windowFromTabDrag(const QMimeData *data);

    // The picture a carried window travels under where the compositor
    // will not move the window itself, its tab's icon and name in Win7's
    // hot colours
    QPixmap tabDragPixmap(const QUrl &url, const QString &label);

    // The detached tab a tab-only drag carries, from its data; false for a
    // whole-window drag, whose tabs arrive by way of their window instead
    static bool stateFromTabDrag(const QMimeData *data, TabState *state);

    // A window made from a tab's saved state, alone in it: detachTab's
    // window, and the one a tab let go on the desktop opens as
    static MainWindow *windowFromState(const TabState &state);

    // Every tab of the other window, put in here at the given place, and that
    // window closed
    void adoptTabs(MainWindow *source, int at);

    // What the session file keeps of this window
    QJsonObject sessionEntry() const;
    void cycleTab(int step);
    void showTabContextMenu(int index, const QPoint &globalPos);
    void updateTabLabel(int index);
    void updateTabStripVisibility();
    void layoutNavigationJoin();

    // The location a new tab or window starts on, Computer as Win+E opens it
    static QUrl startLocation();

    QList<TabState> m_tabs;
    int m_currentTab = 0;

    // Most recently closed last, for Ctrl+Shift+T
    QList<TabState> m_closedTabs;

    // Set by a window this one was dropped on, which takes its tabs once the
    // drag carrying this window has finished
    QPointer<MainWindow> m_joinWindow;
    int m_joinAt = 0;

    // Set by the window a tab-only drag of this window's was dropped on,
    // telling the drag's end it need not put the tab back where it was;
    // escaping the drag sets the other, and puts it back there anyway
    bool m_tabDragConsumed = false;
    bool m_tabDragEscaped = false;
    bool m_tabDragActive = false;

    // Closed by giving its tabs to another window, which the session and the
    // remembered window size take as no closing at all
    bool m_absorbed = false;

    // Where a drag that carried this window meant the pointer to be, until the
    // pointer is first seen over it, which tells the decoration's size
    QPoint m_dropHotSpot;
    bool m_measureDrop = false;

    TabStrip *m_tabStrip = nullptr;
    QWidget *m_captionButtons = nullptr;

    // Put back once the folder of a tab being brought forward has been read
    int m_pendingScroll = -1;

    // A folder counts as used once the window has stayed on it a moment, so
    // passing through on the way somewhere else does not
    QTimer *m_dwellTimer = nullptr;
    QUrl    m_dwellUrl;

    DirectoryModel *m_model = nullptr;
    ComputerModel  *m_computerModel = nullptr;
    ComputerView   *m_computerView = nullptr;

    // A page of the stack like the drives, so Back and Forward move between
    // folders and Control Panel pages in the one window as Win7's do
    ControlPanel::View *m_controlPanelView = nullptr;

    // Swapping whole widgets rather than models keeps the tree bound to the
    // directory model, with no column state bleeding across and nothing to
    // rebind afterwards
    QStackedWidget *m_stack = nullptr;
    CollectionView *m_collection = nullptr;

    // The margin cannot go on the view itself, a stylesheet on a scroll area
    // pulling the whole view into the stylesheet engine
    QWidget *m_listPage = nullptr;

    // In the window rather than the Computer page, so it spans the navigation
    // pane too, and what it carries is decided in one place
    KMessageWidget *m_notification = nullptr;

    // Dismissing hides it for the session, the drive list being rebuilt on
    // every device event and a bar that kept coming back being worse than none
    bool m_notificationDismissed = false;

    Notice m_notice = Notice::None;

    // Set by a navigation the mode redirected, and read by the next location
    // shown, so the strip explains that one page and goes with the next
    bool m_pendingModeRedirect = false;
    bool m_modeRedirected = false;

    // The mode notices' button, which opens Folder Options on the setting
    QAction *m_changeModeAction = nullptr;

    // Shown while a slow directory is read, so the user sees one settled state
    // instead of rows trickling in
    QWidget *m_loadingPage = nullptr;

    QLabel *m_loadingLabel = nullptr;

    // Delayed, since most local folders list in a few milliseconds and flashing
    // a placeholder for that long looks like a glitch
    QTimer *m_loadingTimer = nullptr;
    bool    m_loading = false;

    // An unreadable directory also produces no rows, but is not empty
    bool m_lastLoadFailed = false;

    NavigationPane *m_places = nullptr;
    QSplitter      *m_splitter = nullptr;
    FileView       *m_fileView = nullptr;
    DetailsPane    *m_details = nullptr;
    PreviewPane    *m_previewPane = nullptr;
    QLineEdit      *m_searchBox = nullptr;
    QAction        *m_searchIcon = nullptr;
    QAction        *m_clearSearch = nullptr;
    QStringListModel *m_searchHistory = nullptr;

    // Shown under the command bar only while search results are up
    QWidget *m_searchAgainBar = nullptr;

    QWidget     *m_navBar = nullptr;
    QWidget     *m_navigationJoin = nullptr;
    QWidget     *m_pathBox = nullptr;
    QHBoxLayout *m_pathLayout = nullptr;

    // Fills the address box while a folder is listed, on the same delay as the
    // placeholder page
    QProgressBar *m_pathProgress = nullptr;
    QTimer       *m_pathProgressTimer = nullptr;
    QPropertyAnimation *m_pathProgressFill = nullptr;

    // Present only in edit mode, since rebuilding the trail destroys the editor
    QLineEdit *m_pathEdit = nullptr;

    QPushButton *m_backBtn = nullptr;
    QPushButton *m_forwardBtn = nullptr;

    // The crumb menu is given the arrow and has to look its folder up, where
    // the crumb links carry their own destination in the handler
    QHash<QObject *, QUrl> m_crumbArrows;
    QHash<QObject *, QUrl> m_crumbLinks;
    struct CrumbPart {
        Crumb crumb;
        QLabel *label;
        QLabel *arrow;
    };
    QList<CrumbPart> m_crumbParts;

    QWidget     *m_commandBar = nullptr;
    QWidget *m_computerCommands = nullptr;
    QWidget *m_fileCommands = nullptr;
    QWidget *m_sortButton = nullptr;
    QWidget *m_viewButton = nullptr;
    QWidget *m_revealButton = nullptr;
    QAction *m_actReveal = nullptr;

    // Created once and shared by every menu and the command bar, so they cannot
    // disagree about a command's name or enabled state
    QAction *m_actOpen = nullptr;
    QAction *m_actOpenNewTab = nullptr;
    QAction *m_actOpenNewWindow = nullptr;
    QAction *m_actOpenWith = nullptr;
    QAction *m_actCut = nullptr;
    QAction *m_actCopy = nullptr;
    QAction *m_actPaste = nullptr;
    QAction *m_actCopyPath = nullptr;
    QAction *m_actCreateLink = nullptr;
    QAction *m_actDelete = nullptr;
    QAction *m_actDeleteForever = nullptr;
    QAction *m_actRename = nullptr;
    QAction *m_actNewFolder = nullptr;
    QAction *m_actOpenControlPanel = nullptr;
    QAction *m_actProperties = nullptr;
    QAction *m_actUndo = nullptr;
    QAction *m_actRedo = nullptr;
    QAction *m_actSelectAll = nullptr;
    QAction *m_actInvertSelection = nullptr;
    QAction *m_actRefresh = nullptr;
    QAction *m_actRestore = nullptr;
    QAction *m_actRestoreAll = nullptr;
    QAction *m_actEmptyTrash = nullptr;
    QAction *m_actOpenTerminal = nullptr;
    QAction *m_actShowHidden = nullptr;
    QAction *m_actHideExtensions = nullptr;
    QAction *m_actNewWindow = nullptr;
    QAction *m_actNewTab = nullptr;
    QAction *m_actCloseTab = nullptr;
    QAction *m_actReopenTab = nullptr;
    QAction *m_actClose = nullptr;
    QAction *m_actUp = nullptr;
    QAction *m_actConnectDrives = nullptr;
    QAction *m_actMapDrive = nullptr;
    QAction *m_actSystemProperties = nullptr;
    QAction *m_actPreviewPane = nullptr;
    QAction *m_actDetailsPane = nullptr;
    QAction *m_actExtract = nullptr;
    QAction *m_actOptions = nullptr;
    QAction *m_actOpenAsAdmin = nullptr;
    QAction *m_actUseCheckBoxes = nullptr;

    // Hidden with the Control Panel turned off, where it would only redirect
    QAction *m_actGoControlPanel = nullptr;

    QWidget *m_newButton = nullptr;
    QWidget *m_shareButton = nullptr;

    QActionGroup *m_viewModeGroup = nullptr;
    QActionGroup *m_sortGroup = nullptr;
    QActionGroup *m_groupGroup = nullptr;
    QAction *m_sortAscending = nullptr;
    QAction *m_sortDescending = nullptr;

    // Kept for the window's lifetime, its creation jobs being asynchronous and
    // reporting back through it
    KNewFileMenu *m_newFileMenu = nullptr;

    // Supplies the open with list and the desktop's service menus
    KFileItemActions *m_itemActions = nullptr;

    // Items to select once the lister reports them, not being in the model yet
    // when they are asked for
    QList<QUrl> m_pendingSelection;
    bool m_pendingRename = false;

    // What a rename just finished with, until every one of them is listed
    QList<QUrl> m_awaitingRenamed;

    // A rename edits one item and commits its text as the base name for all of
    // them, so the rest are remembered from the moment the editor opened
    QList<KFileItem> m_batchRename;

    // Touchpads send fractions of a wheel notch, and rounding each away would
    // make zooming do nothing at all on that hardware
    int m_zoomRemainder = 0;

    QString m_freeSpace;
    QUrl    m_freeSpaceUrl;
    QLabel *m_statusLabel = nullptr;

    // Navigating away abandons the query rather than leaving it running against
    // a mount that may never answer
    QPointer<KJob> m_freeSpaceJob;

    // Mutable so the check can stay a const query
    mutable QUrl m_writableUrl;
    mutable bool m_writable = true;

    mutable QList<KFileItem> m_selection;
    mutable bool m_selectionValid = false;

    QList<QUrl> m_history;
    int         m_historyIndex = -1;
    QMap<int, ViewPosition> m_positions;

    // Whether the window is laid out for the Control Panel, and what the user
    // had showing before it was, the panes being put back on the way out
    bool m_controlPanelLayout = false;
    bool m_navigationPaneWasShown = true;
    bool m_detailsPaneWasShown = true;

    // Created on first use: building it at construction loads the
    // multimedia backend (and its codecs) before the first window
    // even shows, for a sound most launches never play
    QSoundEffect *m_navSound = nullptr;
    QSoundEffect *navSound();

};
