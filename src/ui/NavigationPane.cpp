#include "NavigationPane.h"
#include "Branding.h"
#include "FileOps.h"
#include "FolderIcons.h"
#include "FrequentFolders.h"
#include "Settings.h"
#include "DriveLabel.h"
#include "aero/icons.h"
#include "Locations.h"
#include "aero/text.h"
#include "aero/artwork.h"

#include <KDirWatch>
#include <KFilePlacesModel>
#include <KIO/Global>

#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QDialog>
#include <QEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QInputDialog>
#include <QKeyEvent>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QLinearGradient>
#include <QStyledItemDelegate>
#include <QToolTip>
#include <QSet>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>

namespace {

// How long the expander arrows take to fade in or out, in milliseconds
constexpr int kArrowFadeDuration = 500;

class NavigationTree : public QTreeWidget {
    public:
    explicit NavigationTree(QWidget *parent = nullptr)
    : QTreeWidget(parent)
    , m_fade(new QVariantAnimation(this))
    {
        m_fade->setDuration(kArrowFadeDuration);
        connect(m_fade, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
            m_arrowOpacity = value.toReal();
            viewport()->update();
        });
    }

    protected:
    void enterEvent(QEnterEvent *event) override
    {
        fadeArrowsTo(1.0);
        QTreeWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        fadeArrowsTo(0.0);
        QTreeWidget::leaveEvent(event);
    }

    void drawBranches(QPainter *painter, const QRect &rect,
                        const QModelIndex &index) const override
    {
        painter->save();
        painter->setOpacity(m_arrowOpacity);
        QTreeWidget::drawBranches(painter, rect, index);
        painter->restore();
    }

    private:
        void fadeArrowsTo(qreal target)
        {
            m_fade->stop();
            m_fade->setStartValue(m_arrowOpacity);
            m_fade->setEndValue(target);
            m_fade->start();
        }

    QVariantAnimation *m_fade = nullptr;
    qreal m_arrowOpacity = 0.0;
};

// The stand in child that gives a collapsed folder its expander
constexpr int kPlaceholderRole = Qt::UserRole + 1;

// Absent for the headings and for subfolders found by walking the filesystem
constexpr int kPlaceRowRole = Qt::UserRole + 2;

constexpr int kGroupSpacing = 10;

// A folder used often rather than pinned, and a pinned favourite
constexpr int kFrequentRole = Qt::UserRole + 3;
constexpr int kPinnedRole = Qt::UserRole + 4;

// Which library a Libraries row belongs to, primary or included alike
constexpr int kLibraryRole = Qt::UserRole + 5;

// The folder a library saves into: the one the user promoted over the
// XDG default where there is one, and the XDG folder otherwise
QString libraryPrimaryDir(const QString &libraryId)
{
    const QString promoted = Settings::libraryDefaultFolder(libraryId);
    if (!promoted.isEmpty())
        return QDir::cleanPath(promoted);
    const struct {
        const char *id;
        QStandardPaths::StandardLocation location;
    } libraries[] = {
        {"documents", QStandardPaths::DocumentsLocation},
        {"music", QStandardPaths::MusicLocation},
        {"pictures", QStandardPaths::PicturesLocation},
        {"videos", QStandardPaths::MoviesLocation},
    };
    for (const auto &library : libraries) {
        if (libraryId == QLatin1String(library.id))
            return QDir::cleanPath(QStandardPaths::writableLocation(library.location));
    }
    return {};
}

// Windows 10 and 11 list up to ten folders used often
constexpr int kMaxFrequent = 10;

constexpr int kPinSize = 14;
constexpr int kPinMargin = 4;

QRect pinRectFor(const QRect &row)
{
    return QRect(row.right() - kPinMargin - kPinSize + 1,
                 row.top() + (row.height() - kPinSize) / 2, kPinSize, kPinSize);
}

// Windows 7's jump list pin: upright on a pinned row and tilted on a row it
// would pin, on a pale blue square while the pointer is on it
void paintPin(QPainter *painter, const QRect &rect, bool pinned, bool hot, qreal opacity)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setOpacity(opacity);

    if (hot) {
        const QRectF box = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
        QLinearGradient fill(box.topLeft(), box.bottomLeft());
        fill.setColorAt(0.0, QColor(0xEB, 0xF4, 0xFD));
        fill.setColorAt(1.0, QColor(0xDB, 0xEA, 0xFC));
        painter->setPen(QPen(QColor(0x7D, 0xA2, 0xCE), 1));
        painter->setBrush(fill);
        painter->drawRoundedRect(box, 2, 2);
    }

    painter->translate(QRectF(rect).center());
    if (!pinned)
        painter->rotate(45);

    const QColor outline(0x4C, 0x4C, 0x4C);
    QLinearGradient metal(QPointF(-3, 0), QPointF(3, 0));
    metal.setColorAt(0.0, QColor(0xF6, 0xF6, 0xF6));
    metal.setColorAt(1.0, QColor(0xA4, 0xA4, 0xA4));
    painter->setPen(QPen(outline, 1));
    painter->setBrush(metal);
    painter->drawRoundedRect(QRectF(-2.5, -5.5, 5, 2.5), 1, 1);
    painter->drawRect(QRectF(-1.5, -3, 3, 3.5));
    painter->drawRoundedRect(QRectF(-4, 0.5, 8, 1.8), 0.8, 0.8);
    painter->setPen(QPen(outline, 1.2, Qt::SolidLine, Qt::RoundCap));
    painter->drawLine(QPointF(0, 2.6), QPointF(0, 5.6));
    painter->restore();
}

// The rows as the style draws them, with the pin over the right end: always on
// a pinned favourite, and on a folder used often only while it is hovered
class FavoritesDelegate : public QStyledItemDelegate {
public:
    FavoritesDelegate(const QPersistentModelIndex *hot, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_hot(hot)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);

        const bool pinned = index.data(kPinnedRole).toBool();
        const bool frequent = index.data(kFrequentRole).toBool();
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        // Hover only, pinned rows included: a column of pins down the
        // pane's edge is a Windows 10 tell Win7's pane does not have
        if (!hovered || (!pinned && !frequent))
            return;

        const bool hot = m_hot->isValid() && *m_hot == index;
        qreal opacity = 0.75;
        if (hot)
            opacity = 1.0;
        else if (pinned)
            opacity = hovered ? 0.85 : 0.55;
        paintPin(painter, pinRectFor(option.rect), pinned, hot, opacity);
    }

private:
    const QPersistentModelIndex *m_hot;
};

// A spacer row rather than extra height on the headings, since padding a
// heading moves its text but not its expander triangle
QTreeWidgetItem *makeSpacer()
{
    auto *spacer = new QTreeWidgetItem;
    spacer->setFlags(Qt::NoItemFlags);   // not selectable, not clickable
    spacer->setSizeHint(0, QSize(0, kGroupSpacing));
    return spacer;
}

// The places model files these alongside the desktop and downloads with no flag
// to tell them apart, so Win7's libraries split is matched by path
bool isLibraryPlace(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;

    static const QStandardPaths::StandardLocation locations[] = {
        QStandardPaths::DocumentsLocation,
        QStandardPaths::MusicLocation,
        QStandardPaths::PicturesLocation,
        QStandardPaths::MoviesLocation,
    };

    const QString path = QDir::cleanPath(url.toLocalFile());
    for (const auto location : locations) {
        const QString dir = QStandardPaths::writableLocation(location);
        if (!dir.isEmpty() && QDir::cleanPath(dir) == path)
            return true;
    }
    return false;
}

// The place for a folder, shown or hidden
QModelIndex placeFor(const KFilePlacesModel *places, const QUrl &url)
{
    for (int row = 0; row < places->rowCount(); ++row) {
        const QModelIndex index = places->index(row, 0);
        if (places->url(index).matches(url, QUrl::StripTrailingSlash))
            return index;
    }
    return {};
}

// Win7's Favorites start with the desktop and the downloads. KIO bookmarks the
// standard folders only when it first writes the places file, so a file older
// than the folder never gets it, as when a browser makes the downloads folder
// later. Each is bookmarked the first time it exists, and only that once, so
// one the user unpins stays away
void addDefaultFavorites(KFilePlacesModel *places)
{
    // The places file is shared, so the first pane does it for every window
    static bool done = false;
    if (done)
        return;
    done = true;

    const struct {
        QStandardPaths::StandardLocation location;
        QString name;
        QString icon;
    } favorites[] = {
        {QStandardPaths::DesktopLocation, NavigationPane::tr("Desktop"),
         QStringLiteral("user-desktop")},
        {QStandardPaths::DownloadLocation, NavigationPane::tr("Downloads"),
         QStringLiteral("folder-downloads")},
    };

    const QStringList added = Settings::defaultFavoritesAdded();
    QStringList now = added;
    QModelIndex previous;
    for (const auto &favorite : favorites) {
        const QString dir = QDir::cleanPath(QStandardPaths::writableLocation(favorite.location));
        if (dir.isEmpty() || dir == QDir::homePath() || !QFileInfo(dir).isDir())
            continue;
        const QUrl url = QUrl::fromLocalFile(dir);
        if (!added.contains(dir)) {
            // After the one before it, in Win7's order
            if (!placeFor(places, url).isValid())
                places->addPlace(favorite.name, url, favorite.icon, QString(), previous);
            now.append(dir);
        }
        previous = placeFor(places, url);
    }
    if (now != added)
        Settings::setDefaultFavoritesAdded(now);
}

// On a worker thread, since a folder on an unresponsive mount can take seconds
// to list and on the main thread that freezes the whole window
QList<QUrl> scanSubdirectories(const QUrl &url, bool showHidden)
{
    QList<QUrl> children;
    if (!url.isLocalFile())
        return children;

    QDir dir(url.toLocalFile());
    dir.setFilter(QDir::Dirs | QDir::NoDotAndDotDot | (showHidden ? QDir::Hidden : QDir::Filters{}));
    dir.setSorting(QDir::Name | QDir::LocaleAware | QDir::IgnoreCase);

    const QFileInfoList entries = dir.entryInfoList();
    children.reserve(entries.size());
    for (const QFileInfo &entry : entries) {
        // Agreeing with the file list about what friendly mode hides
        if (!showHidden && Branding::isSystemFolder(entry.absoluteFilePath()))
            continue;
        children.append(QUrl::fromLocalFile(entry.absoluteFilePath()));
    }
    return children;
}

// A child whose only job is to make its parent show an expander triangle
void addPlaceholder(QTreeWidgetItem *parent)
{
    auto *placeholder = new QTreeWidgetItem(parent);
    placeholder->setData(0, kPlaceholderRole, true);
}

// True until the item's real subfolders have been read in
bool hasOnlyPlaceholder(QTreeWidgetItem *item)
{
    return item->childCount() == 1
        && item->child(0)->data(0, kPlaceholderRole).toBool();
}

// A row under a collapsed parent is still in the tree, and highlighting it
// would put the selection somewhere the user cannot see
bool isItemVisible(QTreeWidgetItem *item)
{
    for (QTreeWidgetItem *parent = item->parent(); parent; parent = parent->parent()) {
        if (!parent->isExpanded())
            return false;
    }
    return true;
}

} // namespace

NavigationPane::NavigationPane(QWidget *parent)
    : QWidget(parent)
    , m_places(new KFilePlacesModel(this))
    , m_tree(new NavigationTree(this))
    , m_watch(new KDirWatch(this))
    , m_expandSaveTimer(new QTimer(this))
{
    // The branches left open last time, reopened by the first rebuild
    const auto saved = Settings::expandedNavFolders();
    m_expanded = QSet<QUrl>(saved.cbegin(), saved.cend());
    m_savedExpanded = m_expanded;
    m_showHidden = Settings::showHiddenFiles();
    m_expandSaveTimer->setSingleShot(true);
    m_expandSaveTimer->setInterval(400);
    connect(m_expandSaveTimer, &QTimer::timeout, this, &NavigationPane::saveExpanded);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_tree->setColumnCount(1);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setIndentation(14);
    // Uniform heights would ignore the size hints the spacer rows depend on
    m_tree->setUniformRowHeights(false);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setExpandsOnDoubleClick(false);
    Aero::setPointSize(m_tree, 9);

    // Hover tells the delegate which row to show a pin on
    m_tree->setItemDelegate(new FavoritesDelegate(&m_hotPin, m_tree));
    m_tree->setMouseTracking(true);
    m_tree->viewport()->setAttribute(Qt::WA_Hover, true);

    m_tree->setAutoScroll(true);   // edge scrolling during drags, stated

    // Without the proxy the focus keys land on this container, which cannot
    // take the keyboard, and appear to skip the pane entirely
    setFocusProxy(m_tree);
    m_tree->installEventFilter(this);

    // On the viewport, or the tree offers the drop to its own item model
    m_tree->setAcceptDrops(true);
    m_tree->viewport()->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->viewport()->installEventFilter(this);

    // Spring loaded folders, where resting a drag on a collapsed branch opens it
    m_tree->setAutoExpandDelay(700);

    // ID scoped, a declaration only sheet matching everything and pulling every
    // descendant, scroll bars included, into the stylesheet engine
    m_tree->setObjectName("win7NavPane");
    // Win7's navigation pane icons are 24px, not the 16px desktop default
    m_tree->setIconSize(QSize(24, 24));
    m_tree->setStyleSheet(
        Aero::panelSheet(QStringLiteral("win7NavPane"), Aero::Palette::Surface,
                         Qt::RightEdge, Aero::Palette::PaneRule) +
        // No connector lines, just the expander triangle, and the childless
        // qualifier matters on all three or the expander itself goes blank
        "#win7NavPane::branch:!has-children:has-siblings:!adjoins-item,"
        "#win7NavPane::branch:!has-children:has-siblings:adjoins-item,"
        "#win7NavPane::branch:!has-children:!has-siblings:adjoins-item"
        " { border-image: none; image: none; }"
        // Win7's expander glyphs in place of the style's own indicator, taken
        // from a resource since the stylesheet engine loads images by name
        "#win7NavPane::branch:has-children:!has-siblings:closed,"
        "#win7NavPane::branch:has-children:has-siblings:closed"
        " { border-image: none; image: url(:/win7/branch-closed.png); }"
        "#win7NavPane::branch:open:has-children:!has-siblings,"
        "#win7NavPane::branch:open:has-children:has-siblings"
        " { border-image: none; image: url(:/win7/branch-open.png); }");

    // Single click activates here, unlike the file list
    connect(m_tree, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem *item, int) {
        if (item->flags() == Qt::NoItemFlags)
            return;   // a spacer row between groups

        const QUrl url = urlForItem(item);
        if (url.isValid())
            Q_EMIT urlActivated(url);
        else
            item->setExpanded(!item->isExpanded());
    });

    // The highlight sits on the deepest row on show leading to the current
    // folder, so opening or closing a branch moves it
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *item) {
        const QUrl url = urlForItem(item);
        if (url.isValid())
            m_expanded.insert(url);
        scheduleExpandedSave();
        populateChildren(item);
        syncHighlight();
    });
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem *item) {
        m_revealTarget.clear();
        const QUrl url = urlForItem(item);
        if (url.isValid())
            m_expanded.remove(url);
        scheduleExpandedSave();
        syncHighlight();
    });

    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QTreeWidget::customContextMenuRequested,
            this, &NavigationPane::showContextMenu);

    // A folder added or removed elsewhere repopulates the item watching it
    connect(m_watch, &KDirWatch::dirty, this, [this](const QString &path) {
        QTreeWidgetItem *item = itemForUrl(QUrl::fromLocalFile(path));
        if (!item || !item->isExpanded())
            return;
        // Children are only read for an item whose sole child is the
        // placeholder, so the marker goes back first
        while (item->childCount() > 0)
            delete item->takeChild(0);
        addPlaceholder(item);
        populateChildren(item);
    });

    // Before the model's signals are connected, the tree not being built yet
    addDefaultFavorites(m_places);

    // The model repopulates asynchronously and on every plug or unplug, so the
    // tree is rebuilt rather than patched
    connect(m_places, &QAbstractItemModel::modelReset, this, &NavigationPane::rebuild);
    connect(m_places, &QAbstractItemModel::rowsInserted, this, &NavigationPane::rebuild);
    connect(m_places, &QAbstractItemModel::rowsRemoved, this, &NavigationPane::rebuild);
    connect(m_places, &QAbstractItemModel::dataChanged, this, &NavigationPane::rebuild);

    // The signature check leaves the tree alone unless the list really moved
    connect(FrequentFolders::instance(), &FrequentFolders::changed,
            this, &NavigationPane::rebuild);

    root->addWidget(m_tree);
    rebuild();
}

NavigationPane::~NavigationPane()
{
    // The debounced write may not have landed yet
    saveExpanded();
}

KFilePlacesModel *NavigationPane::placesModel() const
{
    return m_places;
}

QUrl NavigationPane::selectedUrl() const
{
    return urlForItem(m_tree->currentItem());
}

void NavigationPane::scheduleExpandedSave()
{
    if (m_expandSaveTimer)
        m_expandSaveTimer->start();
}

void NavigationPane::saveExpanded()
{
    if (m_expandSaveTimer)
        m_expandSaveTimer->stop();
    if (m_savedExpanded == m_expanded)
        return;
    // Merge this window's changes with edits already saved by other windows.
    const auto saved = Settings::expandedNavFolders();
    QSet<QUrl> merged(saved.cbegin(), saved.cend());
    merged.subtract(m_savedExpanded - m_expanded);
    merged.unite(m_expanded - m_savedExpanded);
    Settings::setExpandedNavFolders(merged.values());
    m_savedExpanded = m_expanded;
}

void NavigationPane::refresh()
{
    // Forced, since the labels can change without any of the model moving
    m_placesSignature.clear();
    rebuild();
}

QStringList NavigationPane::placesSignature() const
{
    QStringList signature;
    signature.reserve(m_places->rowCount());
    for (int row = 0; row < m_places->rowCount(); ++row) {
        const QModelIndex index = m_places->index(row, 0);
        // The model's own label rather than the drive one, which asks Solid and
        // is far too expensive to run on every data change
        signature << QStringLiteral("%1|%2|%3|%4|%5")
                         .arg(m_places->url(index).toString(),
                              m_places->text(index),
                              QString::number(int(m_places->groupType(index))),
                              QString::number(m_places->isHidden(index)),
                              QString::number(m_places->setupNeeded(index)));
    }

    for (const char *id : {"documents", "music", "pictures", "videos"}) {
        signature << QStringLiteral("library|%1|%2").arg(QLatin1String(id),
                                                         Settings::libraryFolders(QLatin1String(id)).join(QLatin1Char('|')));
    }

    const bool frequent = Settings::showFrequentFolders();
    signature << QStringLiteral("frequent|%1").arg(frequent);
    if (frequent) {
        // A few beyond what shows, any of them able to move up when a pinned
        // folder is unpinned
        const QList<QUrl> folders = FrequentFolders::instance()->top(kMaxFrequent + 16, {});
        for (const QUrl &url : folders)
            signature << url.toString();
    }
    return signature;
}

QUrl NavigationPane::urlForItem(QTreeWidgetItem *item) const
{
    if (!item)
        return {};
    return item->data(0, Qt::UserRole).toUrl();
}

QTreeWidgetItem *NavigationPane::itemForUrl(const QUrl &url) const
{
    if (!url.isValid())
        return nullptr;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        if (urlForItem(*it).matches(url, QUrl::StripTrailingSlash))
            return *it;
    }
    return nullptr;
}

QTreeWidgetItem *NavigationPane::addGroup(const QString &title, const QIcon &icon, const QUrl &url)
{
    auto *item = new QTreeWidgetItem(m_tree);
    item->setText(0, title);
    item->setIcon(0, icon);
    item->setData(0, kPlaceRowRole, -1);
    if (url.isValid()) {
        item->setData(0, Qt::UserRole, url);
    } else {
        // Enabled so clicks reach the toggle handler, but never selectable
        item->setFlags(Qt::ItemIsEnabled);
    }
    return item;
}

void NavigationPane::addEntry(QTreeWidgetItem *group, const QModelIndex &placeIndex)
{
    const QUrl url = m_places->url(placeIndex);

    // A heading that is itself a destination would otherwise list a child
    // pointing at the same place, where Win7 shows one row
    const QUrl groupUrl = group->data(0, Qt::UserRole).toUrl();
    if (groupUrl.isValid() && groupUrl.matches(url, QUrl::StripTrailingSlash))
        return;

    auto *item = new QTreeWidgetItem(group);
    // One call covers every kind of place; Win7 calls the recent folders
    // Recent Places
    if (url == QUrl(QStringLiteral("recentlyused:/locations")))
        item->setText(0, tr("Recent Places"));
    else
        item->setText(0, Branding::displayName(url, DriveLabel::forPlace(m_places, placeIndex)));
    // Local places wear Win7's folder icons like the tree below them;
    // the places model's own icons are the monochrome desktop set
    if (url.isLocalFile())
        item->setIcon(0, FolderIcons::folder(url, KIO::iconNameForUrl(url)));
    else
        item->setIcon(0, m_places->icon(placeIndex));
    item->setData(0, Qt::UserRole, url);
    item->setData(0, kPlaceRowRole, placeIndex.row());
    if (group == m_favorites
        && m_places->groupType(placeIndex) == KFilePlacesModel::PlacesType) {
        item->setData(0, kPinnedRole, true);
    }
    addPlaceholderIfExpandable(item, url);
}

void NavigationPane::addFrequentEntry(QTreeWidgetItem *group, const QUrl &url)
{
    auto *item = new QTreeWidgetItem(group);
    item->setText(0, Branding::displayName(url, url.fileName()));
    item->setIcon(0, FolderIcons::folder(url, KIO::iconNameForUrl(url)));
    item->setToolTip(0, url.toLocalFile());
    item->setData(0, Qt::UserRole, url);
    item->setData(0, kPlaceRowRole, -1);
    item->setData(0, kFrequentRole, true);
    addPlaceholderIfExpandable(item, url);
}

bool NavigationPane::canPinFolder(const QUrl &url)
{
    // The places model reserves these for the user folder and Libraries.
    return url.isLocalFile() && QDir::cleanPath(url.toLocalFile()) != QDir::homePath()
        && !isLibraryPlace(url);
}

QTreeWidgetItem *NavigationPane::pinnedItem(const QUrl &url) const
{
    if (!m_favorites)
        return nullptr;
    for (int i = 0; i < m_favorites->childCount(); ++i) {
        auto *item = m_favorites->child(i);
        if (item->data(0, kPinnedRole).toBool()
            && urlForItem(item).matches(url, QUrl::StripTrailingSlash))
            return item;
    }
    return nullptr;
}

bool NavigationPane::isPinned(const QUrl &url) const { return pinnedItem(url); }

void NavigationPane::unpinFolder(const QUrl &url)
{
    togglePin(pinnedItem(url));
}

void NavigationPane::pinFolder(const QUrl &url)
{
    if (!url.isLocalFile() || !QFileInfo(url.toLocalFile()).isDir())
        return;

    // Already a place, which only needs showing again if it was hidden
    for (int row = 0; row < m_places->rowCount(); ++row) {
        const QModelIndex index = m_places->index(row, 0);
        if (m_places->url(index).matches(url, QUrl::StripTrailingSlash)) {
            if (m_places->isHidden(index))
                m_places->setPlaceHidden(index, false);
            return;
        }
    }

    QString name = Branding::displayName(url, url.fileName());
    if (name.isEmpty())
        name = url.toLocalFile();
    m_places->addPlace(name, url, KIO::iconNameForUrl(url), QString());
}

void NavigationPane::togglePin(QTreeWidgetItem *item)
{
    if (!item)
        return;
    // Either call rebuilds the tree, so the item is not touched afterwards
    if (item->data(0, kPinnedRole).toBool()) {
        const int row = item->data(0, kPlaceRowRole).toInt();
        if (row >= 0 && row < m_places->rowCount())
            m_places->removePlace(m_places->index(row, 0));
        return;
    }
    if (item->data(0, kFrequentRole).toBool())
        pinFolder(urlForItem(item));
}

bool NavigationPane::hasPin(QTreeWidgetItem *item) const
{
    return item && (item->data(0, kPinnedRole).toBool()
                    || item->data(0, kFrequentRole).toBool());
}

QRect NavigationPane::pinRect(QTreeWidgetItem *item) const
{
    return pinRectFor(m_tree->visualItemRect(item));
}

QList<QUrl> NavigationPane::quickAccessFolders() const
{
    QList<QUrl> folders;
    if (m_favorites) {
        for (int i = 0; i < m_favorites->childCount(); ++i) {
            const QUrl url = urlForItem(m_favorites->child(i));
            if (url.isLocalFile() && !folders.contains(url))
                folders.append(url);
        }
    }
    return folders;
}

void NavigationPane::addFolderEntry(QTreeWidgetItem *group, const QUrl &url,
                                    const QString &name, const QIcon &icon)
{
    auto *item = new QTreeWidgetItem(group);
    item->setText(0, Branding::displayName(url, name));
    item->setIcon(0, icon);
    item->setData(0, Qt::UserRole, url);
    item->setData(0, kPlaceRowRole, -1);
    addPlaceholderIfExpandable(item, url);
}

void NavigationPane::addPlaceholderIfExpandable(QTreeWidgetItem *item, const QUrl &url)
{
    // Local directories only, anything remote meaning a job per node
    if (!url.isLocalFile())
        return;

    const QFileInfo info(url.toLocalFile());
    if (!info.isDir() || !info.isReadable())
        return;

    addPlaceholder(item);
}

void NavigationPane::setShowHiddenFiles(bool show)
{
    if (show == m_showHidden)
        return;
    m_showHidden = show;
    m_placesSignature.clear();
    rebuild();
}

void NavigationPane::populateChildren(QTreeWidgetItem *item)
{
    // Nothing to do unless the only child is the stand in
    if (!hasOnlyPlaceholder(item))
        return;

    const QUrl url = urlForItem(item);
    if (!url.isLocalFile() || m_scanning.contains(url))
        return;

    m_scanning.insert(url);

    // The item is not captured, a rebuild during the scan leaving it dangling,
    // so the result is matched back up by location
    auto *watcher = new QFutureWatcher<QList<QUrl>>(this);
    connect(watcher, &QFutureWatcher<QList<QUrl>>::finished, this,
            [this, watcher, url, hidden = m_showHidden] {
        const QList<QUrl> children = watcher->result();
        watcher->deleteLater();
        m_scanning.remove(url);
        if (hidden == m_showHidden)
            applyChildren(url, children);
        else if (auto *item = itemForUrl(url); item && item->isExpanded())
            populateChildren(item);
    });
    watcher->setFuture(QtConcurrent::run(scanSubdirectories, url, m_showHidden));
}

void NavigationPane::applyChildren(const QUrl &url, const QList<QUrl> &children)
{
    QTreeWidgetItem *item = itemForUrl(url);
    if (!item)
        return;   // the tree was rebuilt while the scan was running

    // Anything but the lone placeholder means the item was repopulated since
    if (!hasOnlyPlaceholder(item))
        return;

    delete item->takeChild(0);

    const QIcon folderIcon = FolderIcons::folder();
    for (const QUrl &childUrl : children) {
        auto *child = new QTreeWidgetItem(item);
        child->setText(0, Branding::displayName(childUrl, childUrl.fileName()));
        child->setIcon(0, folderIcon);
        child->setData(0, Qt::UserRole, childUrl);
        child->setData(0, kPlaceRowRole, -1);
        addPlaceholderIfExpandable(child, childUrl);

        // Expanding schedules that child's own scan, one level per round
        if (m_expanded.contains(childUrl))
            child->setExpanded(true);
    }

    if (url.isLocalFile() && !m_watched.contains(url.toLocalFile())) {
        m_watched.insert(url.toLocalFile());
        m_watch->addDir(url.toLocalFile());
    }

    // The new rows may include the next step towards the current folder
    if (m_revealTarget.isValid())
        continueReveal();
    else
        syncHighlight();
}

void NavigationPane::rebuild()
{
    const auto oldFolders = quickAccessFolders();
    const QStringList signature = placesSignature();
    if (signature == m_placesSignature && m_tree->topLevelItemCount() > 0)
        return;
    m_placesSignature = signature;

    // The tree about to be discarded is what these were taken out for, and
    // leaving them behind accumulates an inotify watch per folder ever opened
    for (const QString &path : std::as_const(m_watched))
        m_watch->removeDir(path);
    m_watched.clear();

    m_tree->clear();
    m_hotPin = QPersistentModelIndex();

    QTreeWidgetItem *favorites = addGroup(tr("Favorites"),
        Aero::themeIcon({"favorites", "bookmarks", "starred"}));
    m_favorites = favorites;
    addFolderEntry(favorites, Locations::home(), tr("Home"),
                   Aero::themeIcon({"go-home", "user-home"}));
    addFolderEntry(favorites, Locations::gallery(), tr("Gallery"),
                   Aero::themeIcon({"folder-pictures", "image-x-generic"}));
    QTreeWidgetItem *libraries = addGroup(tr("Libraries"),
        Aero::themeIcon({"folder-library", "folder-documents", "inode-directory"}));
    QTreeWidgetItem *computer = addGroup(tr("Computer"),
        Aero::themeIcon({"computer", "computer-laptop"}), Locations::computer());
    QTreeWidgetItem *network = addGroup(tr("Network"),
        Aero::themeIcon({"folder-network", "network-workgroup", "network-server"}),
        QUrl(QStringLiteral("remote:/")));

    // Win7's four libraries, always listed and in this order, whether or not
    // the places model has a bookmark for them
    struct Library {
        const char *id;
        QStandardPaths::StandardLocation location;
        QString name;
        QIcon icon;
    };
    const Library libraryFolders[] = {
        {"documents", QStandardPaths::DocumentsLocation, tr("Documents"),
         Aero::themeIcon({"folder-documents", "folder"})},
        {"music", QStandardPaths::MusicLocation, tr("Music"),
         Aero::themeIcon({"folder-music", "folder-sound", "folder"})},
        {"pictures", QStandardPaths::PicturesLocation, tr("Pictures"),
         Aero::themeIcon({"folder-pictures", "folder-image", "folder"})},
        {"videos", QStandardPaths::MoviesLocation, tr("Videos"),
         Aero::themeIcon({"folder-videos", "folder-video", "folder"})},
    };
    QHash<QString, QModelIndex> libraryPlaces;
    QSet<QString> hiddenLibraries;
    // Win7 lists the drives under Computer before the network locations, which
    // the places model files first
    QList<QModelIndex> networkLocations;
    QSet<QString> computerPaths;

    for (int row = 0; row < m_places->rowCount(); ++row) {
        const QModelIndex index = m_places->index(row, 0);
        const QUrl placeUrl = m_places->url(index);
        const bool library = m_places->groupType(index) == KFilePlacesModel::PlacesType
            && isLibraryPlace(placeUrl);

        if (m_places->isHidden(index)) {
            // A library hidden here stays hidden rather than coming back below
            if (library)
                hiddenLibraries.insert(QDir::cleanPath(placeUrl.toLocalFile()));
            continue;
        }

        QTreeWidgetItem *group = nullptr;
        switch (m_places->groupType(index)) {
        case KFilePlacesModel::PlacesType: {
            // Win7 keeps no home entry here, it being a third route to a place
            // the other two groups already reach
            const bool isHome = placeUrl.isLocalFile()
                && QDir::cleanPath(placeUrl.toLocalFile()) == QDir::homePath();
            if (isHome)
                continue;

            // Win7's Recycle Bin lives on the desktop, not in Favorites
            if (placeUrl.scheme() == QLatin1String("trash"))
                continue;

            if (library) {
                libraryPlaces.insert(QDir::cleanPath(placeUrl.toLocalFile()), index);
                continue;
            }
            group = favorites;
            break;
        }
        case KFilePlacesModel::RecentlySavedType:
            // Win7's Favorites has Recent Places, but no list of recent files
            // and nothing like KDE's Modified Today and Modified Yesterday
            if (placeUrl.scheme() != QLatin1String("recentlyused")
                || !placeUrl.path().startsWith(QLatin1String("/locations")))
                continue;
            group = favorites;
            break;
        case KFilePlacesModel::DevicesType:
        case KFilePlacesModel::RemovableDevicesType:
            // Left out here as on the Computer page, so the two agree
            if (m_places->setupNeeded(index))
                continue;
            group = computer;
            break;
        case KFilePlacesModel::RemoteType:
            // The Network heading itself, or a network location, which Win7
            // keeps in the Computer folder as the Computer page does
            if (placeUrl.scheme() == QLatin1String("remote")) {
                group = network;
                break;
            }
            networkLocations.append(index);
            continue;
        default:
            continue;   // saved searches, tags and anything new upstream adds
        }
        addEntry(group, index);
        if (group == computer && placeUrl.isLocalFile())
            computerPaths.insert(QDir::cleanPath(placeUrl.toLocalFile()));
    }

    const QIcon windowsDriveIcon = Aero::themeIcon({"drive-harddisk"});
    for (const auto &drive : DriveLabel::mountedWindowsDrives()) {
        const QString path = QDir::cleanPath(drive.url.toLocalFile());
        if (!computerPaths.contains(path)) {
            addFolderEntry(computer, drive.url, drive.name, windowsDriveIcon);
            computerPaths.insert(path);
        }
    }

    for (const QModelIndex &index : std::as_const(networkLocations))
        addEntry(computer, index);

    for (const Library &library : libraryFolders) {
        // The default save location, promoted over the XDG folder where
        // the user asked for one; the XDG folder then rides along in the
        // included list like any other folder of the library
        const QString dir = QDir::cleanPath(libraryPrimaryDir(QLatin1String(library.id)));
        if (dir.isEmpty() || dir == QDir::homePath() || hiddenLibraries.contains(dir))
            continue;
        const auto place = libraryPlaces.constFind(dir);
        const int childrenBefore = libraries->childCount();
        if (place != libraryPlaces.constEnd())
            addEntry(libraries, place.value());
        else if (QFileInfo(dir).isDir())
            addFolderEntry(libraries, QUrl::fromLocalFile(dir), library.name, library.icon);
        if (libraries->childCount() > childrenBefore) {
            libraries->child(libraries->childCount() - 1)
                ->setData(0, kLibraryRole, QLatin1String(library.id));
        }

        // The folders included in this library ride right under it, with
        // the library's own icon, so the group reads as one library. No
        // library role on these rows: they are folders in their own right,
        // and their Properties are the folder's, not the library's.
        for (const QString &included : Settings::libraryFolders(QLatin1String(library.id))) {
            const QString clean = QDir::cleanPath(included);
            if (clean == dir || !QFileInfo(clean).isDir())
                continue;
            addFolderEntry(libraries, QUrl::fromLocalFile(clean),
                           QFileInfo(clean).fileName(), library.icon);
        }
    }

    // After the pinned ones, leaving out anything the pane already lists
    if (Settings::showFrequentFolders()) {
        QSet<QString> listed;
        for (QTreeWidgetItem *group : {favorites, libraries, computer}) {
            for (int i = 0; i < group->childCount(); ++i) {
                const QUrl url = urlForItem(group->child(i));
                if (url.isLocalFile())
                    listed.insert(QDir::cleanPath(url.toLocalFile()));
            }
        }
        const QList<QUrl> frequent = FrequentFolders::instance()->top(kMaxFrequent, listed);
        for (const QUrl &url : frequent)
            addFrequentEntry(favorites, url);
    }

    // Win7 opens with the groups expanded, and an empty heading would sit there
    // with an expander revealing nothing
    for (QTreeWidgetItem *group : {favorites, libraries, computer, network}) {
        if (group->childCount() > 0) {
            group->setExpanded(true);
        } else if (!group->data(0, Qt::UserRole).toUrl().isValid()) {
            if (group == m_favorites)
                m_favorites = nullptr;
            delete group;   // a heading with neither children nor a destination
        }
    }

    // Each expand starts a scan whose children reopen in turn as results land
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        const QUrl url = urlForItem(*it);
        if (url.isValid() && m_expanded.contains(url))
            (*it)->setExpanded(true);
    }

    // After the empty headings are gone, so a dropped group leaves no double
    // gap, and backwards so the indices ahead stay valid as rows are inserted
    for (int i = m_tree->topLevelItemCount() - 1; i >= 0; --i)
        m_tree->insertTopLevelItem(i, makeSpacer());

    if (oldFolders != quickAccessFolders())
        Q_EMIT quickAccessChanged();

    setCurrentUrl(m_currentUrl);
}

void NavigationPane::setCurrentUrl(const QUrl &url)
{
    if (m_currentUrl != url)
        m_revealTarget.clear();
    m_currentUrl = url;
    if (m_revealTarget.isValid())
        continueReveal();
    else
        syncHighlight();
}

void NavigationPane::revealFolder(const QUrl &folder)
{
    m_revealTarget = folder;
    m_tree->setFocus(Qt::ShortcutFocusReason);
    continueReveal();
}

void NavigationPane::continueReveal()
{
    // Walk just the requested branch. Each unloaded level resumes here
    // when its existing asynchronous directory scan finishes.
    auto *item = highlightTarget(m_revealTarget, false);
    if (!item) {
        m_revealTarget.clear();
        return;
    }
    for (auto *parent = item->parent(); parent; parent = parent->parent())
        parent->setExpanded(true);
    m_tree->setCurrentItem(item);
    m_tree->scrollToItem(item);
    if (!urlForItem(item).matches(m_revealTarget, QUrl::StripTrailingSlash)
        && hasOnlyPlaceholder(item)) {
        item->setExpanded(true);
        populateChildren(item);
        return;
    }
    m_revealTarget.clear();
}

QTreeWidgetItem *NavigationPane::highlightTarget(const QUrl &folder, bool visibleOnly) const
{
    if (!folder.isValid())
        return nullptr;

    const bool local = folder.isLocalFile();
    QString target;
    if (local)
        target = QDir::cleanPath(folder.toLocalFile());

    // Every row rather than the places model's closest entry, the tree also
    // carrying headings that are destinations and subfolders found on disk
    QTreeWidgetItem *best = nullptr;
    int bestLength = -1;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        const QUrl url = urlForItem(*it);
        if (!url.isValid() || (visibleOnly && !isItemVisible(*it)))
            continue;

        // The folder itself beats any ancestor, wherever it turns up
        if (url.matches(folder, QUrl::StripTrailingSlash))
            return *it;

        if (!local || !url.isLocalFile())
            continue;

        // Only a folder the current one is inside of, so /home/a must not
        // count as containing /home/ab
        const QString path = QDir::cleanPath(url.toLocalFile());
        QString prefix = path;
        if (!prefix.endsWith(QLatin1Char('/')))
            prefix += QLatin1Char('/');
        if (!target.startsWith(prefix))
            continue;
        if (path.length() > bestLength) {
            bestLength = path.length();
            best = *it;
        }
    }
    return best;
}

void NavigationPane::syncHighlight()
{
    // Nothing is expanded from here, the pane marking where the folder lies
    // rather than opening itself up to it
    if (m_tree->hasFocus() && m_tree->currentItem())
        return; // a background scan must not undo keyboard selection
    QTreeWidgetItem *item = highlightTarget(m_currentUrl);
    if (m_tree->currentItem() == item)
        return;

    QSignalBlocker blocker(m_tree);
    m_tree->clearSelection();
    m_tree->setCurrentItem(item);
    if (item)
        m_tree->scrollToItem(item);
}

void NavigationPane::showLibraryProperties(const QString &libraryId,
                                           const QString &primaryDir)
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Library Properties"));
    auto *root = new QVBoxLayout(&dialog);
    root->addWidget(Aero::label(
        tr("Folders included in this library. The first is the default "
           "save location.")));

    auto *list = new QListWidget;
    Aero::setPointSize(list, 9);
    list->setMinimumSize(420, 160);
    root->addWidget(list);

    auto *primary = new QListWidgetItem(
        tr("%1 (default save location)").arg(primaryDir), list);
    primary->setFlags(Qt::ItemIsEnabled);
    primary->setData(Qt::UserRole, primaryDir);
    for (const QString &path : Settings::libraryFolders(libraryId)) {
        auto *item = new QListWidgetItem(path, list);
        item->setData(Qt::UserRole, path);
    }
    if (list->count() > 1)
        list->setCurrentRow(1);

    auto *row = new QHBoxLayout;
    auto *add = new QPushButton(tr("Include..."));
    auto *remove = new QPushButton(tr("Remove"));
    auto *promote = new QPushButton(tr("Set as default"));
    auto *close = new QPushButton(tr("Close"));
    for (QPushButton *button : {add, remove, promote, close}) {
        Aero::setPointSize(button, 9);
        button->setFixedSize(75, 23);
    }
    row->addWidget(add);
    row->addWidget(remove);
    row->addWidget(promote);
    row->addStretch(1);
    row->addWidget(close);
    root->addLayout(row);

    const auto refreshRemove = [list, remove, promote] {
        QListWidgetItem *current = list->currentItem();
        const bool includedRow = current != nullptr && list->row(current) > 0;
        remove->setEnabled(includedRow);
        promote->setEnabled(includedRow);
    };
    connect(list, &QListWidget::itemSelectionChanged, &dialog, refreshRemove);
    refreshRemove();

    connect(add, &QPushButton::clicked, &dialog, [&dialog, list, libraryId, this] {
        const QString dirPath = QFileDialog::getExistingDirectory(
            &dialog, tr("Include a folder in this library"));
        if (dirPath.isEmpty())
            return;
        const QString clean = QDir::cleanPath(dirPath);
        QStringList included = Settings::libraryFolders(libraryId);
        if (included.contains(clean))
            return;
        included.append(clean);
        Settings::setLibraryFolders(libraryId, included);
        auto *item = new QListWidgetItem(clean, list);
        item->setData(Qt::UserRole, clean);
        list->setCurrentItem(item);
        m_placesSignature.clear();
        rebuild();
    });

    connect(remove, &QPushButton::clicked, &dialog,
            [&dialog, list, libraryId, refreshRemove, this] {
        QListWidgetItem *current = list->currentItem();
        if (!current || list->row(current) == 0)
            return;
        const QString path = current->data(Qt::UserRole).toString();
        QStringList included = Settings::libraryFolders(libraryId);
        included.removeAll(path);
        Settings::setLibraryFolders(libraryId, included);
        delete current;
        refreshRemove();
        m_placesSignature.clear();
        rebuild();
    });

    // The chosen folder becomes the default save location; the folder it
    // replaces joins the included list, from where it can be promoted
    // back or removed like any other included folder.
    connect(promote, &QPushButton::clicked, &dialog,
            [&dialog, list, libraryId, refreshRemove, this] {
        QListWidgetItem *current = list->currentItem();
        if (!current || list->row(current) == 0)
            return;
        const QString chosen = current->data(Qt::UserRole).toString();
        const QString replaced = list->item(0)->data(Qt::UserRole).toString();
        QStringList included = Settings::libraryFolders(libraryId);
        included.removeAll(chosen);
        if (!replaced.isEmpty() && replaced != chosen)
            included.prepend(replaced);
        Settings::setLibraryFolders(libraryId, included);
        Settings::setLibraryDefaultFolder(libraryId, chosen);

        list->clear();
        auto *primary = new QListWidgetItem(
            tr("%1 (default save location)").arg(chosen), list);
        primary->setFlags(Qt::ItemIsEnabled);
        primary->setData(Qt::UserRole, chosen);
        for (const QString &path : included) {
            auto *item = new QListWidgetItem(path, list);
            item->setData(Qt::UserRole, path);
        }
        if (list->count() > 1)
            list->setCurrentRow(1);
        refreshRemove();
        m_placesSignature.clear();
        rebuild();
    });

    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

void NavigationPane::showItemProperties(QTreeWidgetItem *item)
{
    if (!item)
        return;
    // Only the library's own row, which carries the role, opens the
    // library dialog; a folder included in it opens as the folder it is.
    const QString libraryId = item->data(0, kLibraryRole).toString();
    if (!libraryId.isEmpty()) {
        showLibraryProperties(libraryId, libraryPrimaryDir(libraryId));
        return;
    }
    const QUrl url = urlForItem(item);
    if (!url.isValid())
        return;
    if (Locations::isComputer(url)) {
        Q_EMIT systemPropertiesRequested();
        return;
    }
    // Drives, folders and remote places all have properties worth
    // showing; the recycle bin and the headings have none.
    if (url.scheme() == QLatin1String("trash"))
        return;
    FileOps::showProperties({KFileItem(url)}, window());
}

void NavigationPane::showContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    if (!item || item->flags() == Qt::NoItemFlags)
        return;

    const QUrl url = urlForItem(item);
    const int placeRow = item->data(0, kPlaceRowRole).toInt();
    QModelIndex placeIndex;
    if (placeRow >= 0)
        placeIndex = m_places->index(placeRow, 0);

    QMenu menu(this);

    if (url.isValid()) {
        menu.addAction(tr("Open"), this, [this, url] { Q_EMIT urlActivated(url); });
        menu.addAction(tr("Open in new tab"), this,
                       [this, url] { Q_EMIT newTabRequested(url, false); });
        menu.addAction(tr("Open in new window"), this,
                       [this, url] { Q_EMIT newWindowRequested(url); });
        menu.addSeparator();
    }

    // Win7's heading menu, with Windows 10's choices for the folders used often
    if (item == m_favorites) {
        QAction *add = menu.addAction(tr("Add current location to Favorites"), this,
                                      [this] { pinFolder(m_currentUrl); });
        add->setEnabled(m_currentUrl.isLocalFile());
        menu.addSeparator();
        QAction *frequent = menu.addAction(tr("Show frequently used folders"));
        frequent->setCheckable(true);
        frequent->setChecked(Settings::showFrequentFolders());
        connect(frequent, &QAction::toggled, this, [](bool on) {
            Settings::setShowFrequentFolders(on);
            FrequentFolders::instance()->refreshViews();
        });
        menu.addAction(tr("Clear frequently used folders"), this,
                       [] { FrequentFolders::instance()->clear(); });
        menu.addSeparator();
    }

    // A Libraries row, primary or one of the folders included in it
    const QString libraryId = item->data(0, kLibraryRole).toString();
    if (!libraryId.isEmpty()) {
        menu.addAction(tr("Include a folder..."), this, [this, libraryId] {
            const QString dir = QFileDialog::getExistingDirectory(
                this, tr("Include a folder in this library"));
            if (dir.isEmpty())
                return;
            QStringList included = Settings::libraryFolders(libraryId);
            const QString clean = QDir::cleanPath(dir);
            if (!included.contains(clean)) {
                included.append(clean);
                Settings::setLibraryFolders(libraryId, included);
                m_placesSignature.clear();
                rebuild();
            }
        });
        menu.addAction(tr("Library properties..."), this,
                       [this, libraryId] {
                           showLibraryProperties(libraryId, libraryPrimaryDir(libraryId));
                       });
        menu.addSeparator();
    }

    if (url.scheme() == QLatin1String("trash")) {
        menu.addAction(tr("Empty Recycle Bin"), this,
                       [this] { Q_EMIT emptyTrashRequested(); });
        menu.addSeparator();
    }

    if (Locations::isComputer(url)) {
        menu.addAction(tr("Connect drives..."), this,
                       [this] { Q_EMIT connectDrivesRequested(); });
        menu.addSeparator();
    }

    if (url.scheme() == QLatin1String("remote")) {
        menu.addAction(tr("Map network drive..."), this,
                       [this] { Q_EMIT mapDriveRequested(); });
        menu.addSeparator();
    }

    // A subfolder found on the filesystem has no bookmark behind it to edit
    if (placeIndex.isValid()) {
        const bool device = m_places->isDevice(placeIndex);

        menu.addAction(tr("Rename..."), this, [this, placeIndex] {
            bool ok = false;
            const QString name = QInputDialog::getText(
                this, tr("Rename"), tr("Name:"), QLineEdit::Normal,
                m_places->text(placeIndex), &ok);
            if (ok && !name.isEmpty()) {
                m_places->editPlace(placeIndex, name, m_places->url(placeIndex),
                                    m_places->icon(placeIndex).name());
            }
        });

        if (!device) {
            // Devices come from the system, so removing one could only mean
            // hiding it, which is the entry below
            const bool pinned = item->data(0, kPinnedRole).toBool();
            menu.addAction(pinned ? tr("Unpin from Favorites") : tr("Remove"), this,
                           [this, placeIndex] { m_places->removePlace(placeIndex); });
        }
        menu.addAction(tr("Hide"), this, [this, placeIndex] {
            m_places->setPlaceHidden(placeIndex, true);
        });

        menu.addSeparator();
        QAction *up = menu.addAction(tr("Move up"));
        up->setEnabled(placeRow > 0);
        connect(up, &QAction::triggered, this,
                [this, placeRow] { m_places->movePlace(placeRow, placeRow - 1); });
        QAction *down = menu.addAction(tr("Move down"));
        down->setEnabled(placeRow < m_places->rowCount() - 1);
        connect(down, &QAction::triggered, this,
                [this, placeRow] { m_places->movePlace(placeRow, placeRow + 2); });
        menu.addSeparator();
    } else if (url.isLocalFile()) {
        menu.addAction(tr("Pin to Favorites"), this, [this, url] { pinFolder(url); });
        if (item->data(0, kFrequentRole).toBool()) {
            menu.addAction(tr("Remove from Favorites"), this,
                           [url] { FrequentFolders::instance()->remove(url); });
        }
        menu.addSeparator();
    }

    QAction *showHidden = menu.addAction(tr("Unhide all places"));
    connect(showHidden, &QAction::triggered, this, [this] {
        // Unhides everything at once, as Win7's own restore does
        for (int row = 0; row < m_places->rowCount(); ++row) {
            const QModelIndex index = m_places->index(row, 0);
            if (m_places->isHidden(index))
                m_places->setPlaceHidden(index, false);
        }
    });

    if (url.isLocalFile() && libraryId.isEmpty()) {
        menu.addSeparator();
        menu.addAction(tr("Properties"), this, [this, url] {
            FileOps::showProperties({KFileItem(url)}, window());
        });
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

bool NavigationPane::handleTreeKey(QKeyEvent *key)
{
    auto *item = m_tree->currentItem();
    if (!item || item->flags() == Qt::NoItemFlags)
        return false;
    const auto mods = key->modifiers() & ~Qt::KeypadModifier;
    const int code = key->key();
    const auto url = urlForItem(item);
    m_revealTarget.clear();
    if ((code == Qt::Key_F10 && mods == Qt::ShiftModifier)
        || (code == Qt::Key_Menu && !mods)) {
        m_tree->scrollToItem(item);
        showContextMenu(m_tree->visualItemRect(item).center());
        return true;
    }
    if (code == Qt::Key_Return || code == Qt::Key_Enter) {
        if (key->isAutoRepeat())
            return true;
        if (mods.testFlag(Qt::AltModifier))
            showItemProperties(item);
        else if (mods == Qt::ControlModifier && url.isValid())
            Q_EMIT newTabRequested(url, true);
        else if (mods == Qt::ShiftModifier && url.isValid())
            Q_EMIT newWindowRequested(url);
        else if (!mods && url.isValid())
            Q_EMIT urlActivated(url);
        else if (!mods)
            item->setExpanded(!item->isExpanded());
        else
            return false;
        return true;
    }
    if (!mods && (code == Qt::Key_Plus || code == Qt::Key_Minus)) {
        item->setExpanded(code == Qt::Key_Plus);
        return true;
    }
    return false;
}

bool NavigationPane::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_tree && event->type() == QEvent::KeyPress)
        return handleTreeKey(static_cast<QKeyEvent *>(event));
    if (watched == m_tree->viewport() && event->type() == QEvent::MouseButtonPress)
        m_revealTarget.clear();
    if (watched != m_tree->viewport())
        return QWidget::eventFilter(watched, event);

    const auto targetAt = [this](const QPoint &pos) {
        QTreeWidgetItem *item = m_tree->itemAt(pos);
        const QUrl url = urlForItem(item);
        // Computer is not a directory and nothing can be copied into it
        if (Locations::isComputer(url) || Locations::isCollection(url))
            return QUrl();
        return url;
    };

    // Pinning only links to the folder, and an action the source can take as a
    // move would be wrong whatever the source then made of it
    const auto pinAction = [](const QDropEvent *drop) {
        return drop->possibleActions().testFlag(Qt::LinkAction) ? Qt::LinkAction
                                                                : Qt::CopyAction;
    };

    // Folders dropped on the Favorites heading are pinned, as in Win7
    const auto pinnableDrop = [this](const QMimeData *mime, const QPoint &pos) {
        if (!m_favorites || m_tree->itemAt(pos) != m_favorites || !mime->hasUrls())
            return false;
        const QList<QUrl> urls = mime->urls();
        return std::any_of(urls.cbegin(), urls.cend(), [](const QUrl &url) {
            return url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir();
        });
    };

    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QPoint pos = mouse->position().toPoint();
        QTreeWidgetItem *item = m_tree->itemAt(pos);
        if (mouse->button() == Qt::LeftButton) {
            m_skipRowClick = false;
            // Alt is a flag, not an exact match, and an Alt press on empty
            // ground or a heading is consumed too: no expand toggle, no
            // activation on the release.
            if (mouse->modifiers().testFlag(Qt::AltModifier)) {
                m_skipRowClick = true;
                if (item && event->type() == QEvent::MouseButtonDblClick)
                    showItemProperties(item);
                return true;
            }
        }
        if (mouse->button() == Qt::LeftButton && hasPin(item) && pinRect(item).contains(pos)) {
            m_skipRowClick = true;
            togglePin(item);
            return true;
        }
        if (mouse->button() != Qt::MiddleButton || event->type() != QEvent::MouseButtonPress)
            break;
        const QUrl url = urlForItem(item);
        if (url.isValid())
            Q_EMIT newTabRequested(url, mouse->modifiers().testFlag(Qt::ShiftModifier));
        return true;
    }
    case QEvent::MouseButtonRelease:
        if (m_skipRowClick && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
            m_skipRowClick = false;
            return true;
        }
        break;
    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QPoint pos = mouse->position().toPoint();
        QTreeWidgetItem *item = m_tree->itemAt(pos);
        QPersistentModelIndex hot;
        if (hasPin(item) && pinRect(item).contains(pos))
            hot = QPersistentModelIndex(m_tree->indexFromItem(item));
        if (hot != m_hotPin) {
            m_hotPin = hot;
            m_tree->viewport()->update();
        }
        break;
    }
    case QEvent::Leave:
        if (m_hotPin.isValid()) {
            m_hotPin = QPersistentModelIndex();
            m_tree->viewport()->update();
        }
        break;
    case QEvent::ToolTip: {
        auto *help = static_cast<QHelpEvent *>(event);
        QTreeWidgetItem *item = m_tree->itemAt(help->pos());
        if (hasPin(item) && pinRect(item).contains(help->pos())) {
            QToolTip::showText(help->globalPos(), item->data(0, kPinnedRole).toBool()
                                                      ? tr("Unpin from Favorites")
                                                      : tr("Pin to Favorites"),
                               m_tree->viewport());
            return true;
        }
        break;
    }
    case QEvent::DragEnter: {
        auto *drag = static_cast<QDragEnterEvent *>(event);
        if (drag->mimeData()->hasUrls()) {
            drag->acceptProposedAction();
            return true;
        }
        break;
    }
    case QEvent::DragMove: {
        auto *drag = static_cast<QDragMoveEvent *>(event);
        const QPoint pos = drag->position().toPoint();
        if (pinnableDrop(drag->mimeData(), pos)) {
            drag->setDropAction(pinAction(drag));
            drag->accept();
            m_tree->setCurrentItem(m_favorites);
            return true;
        }
        const QUrl target = targetAt(pos);
        if (drag->mimeData()->hasUrls() && target.isValid()) {
            drag->acceptProposedAction();
            m_tree->setCurrentItem(m_tree->itemAt(pos));
        } else {
            drag->ignore();
        }
        return true;
    }
    case QEvent::Drop: {
        auto *drop = static_cast<QDropEvent *>(event);
        if (pinnableDrop(drop->mimeData(), drop->position().toPoint())) {
            const QList<QUrl> urls = drop->mimeData()->urls();
            drop->setDropAction(pinAction(drop));
            drop->accept();
            for (const QUrl &url : urls)
                pinFolder(url);
            return true;
        }
        const QUrl target = targetAt(drop->position().toPoint());
        if (target.isValid()) {
            Q_EMIT dropped(drop, target);
            drop->acceptProposedAction();
        }
        // Consumed either way, or the tree makes rows out of the dropped files
        return true;
    }
    default:
        break;
    }

    return QWidget::eventFilter(watched, event);
}
