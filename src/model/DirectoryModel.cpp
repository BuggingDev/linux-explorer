#include "DirectoryModel.h"
#include "Branding.h"
#include "FolderIcons.h"
#include "GitStatus.h"
#include "Settings.h"
#include "Win7Format.h"
#include "aero/palette.h"

#include <KDirLister>
#include <KDirModel>
#include <KDirSortFilterProxyModel>
#include <KIO/Global>
#include <KIO/Job>
#include <KIO/Paste>
#include <KIO/SimpleJob>
#include <KUrlMimeData>
#include <kio_version.h>

#include <QApplication>
#include <QBrush>
#include <QClipboard>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QIcon>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QSet>
#include <QTextStream>
#include <QTimer>
#include <QtConcurrentRun>

namespace {

// Windows ghosts hidden entries rather than greying them
constexpr qreal kHiddenIconOpacity = 0.45;

// Fainter still, so a cut hidden file stays distinguishable
constexpr qreal kCutIconOpacity = 0.30;

// Comfortably more than a screenful in any view mode
constexpr int kMaxFadedIcons = 512;

struct FolderIcon {
    QString custom;
    bool hasContents = false;
};

// Run on a worker. Only paths cross the thread boundary, never model
// indexes, KFileItems, or GUI resources.
FolderIcon readFolderIcon(const QUrl &url)
{
    const QDir dir(url.toLocalFile());
    QFile file(dir.filePath(QStringLiteral(".directory")));
    if (QFileInfo(file).isFile() && file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool inEntry = false;
        QTextStream stream(&file);
        while (!stream.atEnd()) {
            const QString line = stream.readLine().trimmed();
            if (line.startsWith(QLatin1Char('['))) {
                inEntry = line.compare(QLatin1String("[Desktop Entry]"),
                                       Qt::CaseInsensitive) == 0;
            } else if (inEntry && line.startsWith(QLatin1String("Icon="))) {
                const QString name = line.mid(5).trimmed();
                if (!name.isEmpty())
                    return {name, false};
            }
        }
    }
    // A directory containing only hidden entries looks empty in Explorer.
    return {{}, !dir.isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot)};
}

// What the details view starts with, the rest coming from the header menu
const QList<int> &defaultColumns()
{
    static const QList<int> columns = {
        DirectoryModel::Name,
        DirectoryModel::Size,
        DirectoryModel::ModifiedTime,
        DirectoryModel::Type,
    };
    return columns;
}

// KIO's own date column prefers a relative wording, which is useless in a
// column where the point is comparing rows, and the system locale is used
// rather than the default since the two disagree over how a date is written
QString formatTimestamp(const QDateTime &when)
{
    if (!when.isValid())
        return {};
    const QLocale locale = QLocale::system();
    // The short format writes the year with two digits, where Win7 writes
    // all four; widen whichever the locale's short form uses
    QString dateFormat = locale.dateFormat(QLocale::ShortFormat);
    if (!dateFormat.contains(QStringLiteral("yyyy")))
        dateFormat.replace(QStringLiteral("yy"), QStringLiteral("yyyy"));
    return locale.toString(when.date(), dateFormat)
         + QLatin1Char(' ')
         + locale.toString(when.time(), QLocale::ShortFormat);
}

// A missing or inaccessible parent must terminate the walk too.
QString repositoryRoot(const QString &folder)
{
    QDir dir(folder);
    do {
        if (dir.exists(QStringLiteral(".git")))
            return dir.absolutePath();
    } while (!dir.isRoot() && dir.cdUp());
    return {};
}

} // namespace

// KDirModel stops at seven columns, and Date created / Date accessed are
// not among them. This pass between it and the column proxy presents those
// two extra columns (7 and 8, always, the proxy above deciding which show),
// answering their sort values from the items' times; every other column is
// the source's own, forwarded unchanged. The listing is flat, so parents
// are always the invalid index and row signals forward one to one
class VirtualColumnsProxy : public QAbstractProxyModel {
public:
    explicit VirtualColumnsProxy(QObject *parent = nullptr)
        : QAbstractProxyModel(parent)
    {
    }

    void setSourceModel(QAbstractItemModel *source) override
    {
        QAbstractProxyModel::setSourceModel(source);
        if (!source)
            return;

        connect(source, &QAbstractItemModel::rowsAboutToBeInserted, this,
                [this](const QModelIndex &, int first, int last) {
                    beginInsertRows(QModelIndex(), first, last);
                });
        connect(source, &QAbstractItemModel::rowsInserted, this,
                [this] { endInsertRows(); });
        connect(source, &QAbstractItemModel::rowsAboutToBeRemoved, this,
                [this](const QModelIndex &, int first, int last) {
                    beginRemoveRows(QModelIndex(), first, last);
                });
        connect(source, &QAbstractItemModel::rowsRemoved, this,
                [this] { endRemoveRows(); });
        connect(source, &QAbstractItemModel::modelAboutToBeReset, this,
                [this] { beginResetModel(); });
        connect(source, &QAbstractItemModel::modelReset, this,
                [this] { endResetModel(); });
        connect(source, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex &first, const QModelIndex &last, const QList<int> &roles) {
            // KDirModel also signals changes to its root and nested directories.
            if (!first.isValid() || !last.isValid() || first.parent().isValid())
                return;
            Q_EMIT dataChanged(mapFromSource(first), mapFromSource(last), roles);
        });
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        if (parent.isValid() || !sourceModel())
            return 0;
        return sourceModel()->rowCount(QModelIndex());
    }

    int columnCount(const QModelIndex &parent = QModelIndex()) const override
    {
        if (parent.isValid() || !sourceModel())
            return 0;
        return sourceModel()->columnCount(QModelIndex()) + 2;
    }

    QModelIndex index(int row, int column, const QModelIndex &parent) const override
    {
        if (parent.isValid() || row < 0 || column < 0
            || column >= columnCount() || row >= rowCount())
            return {};
        // This is a flat model. mapToSource resolves the row only when a
        // caller needs its data, including after insertions and removals.
        return createIndex(row, column);
    }

    QModelIndex parent(const QModelIndex &) const override { return {}; }

    QModelIndex mapToSource(const QModelIndex &proxyIndex) const override
    {
        if (!proxyIndex.isValid() || !sourceModel())
            return {};
        const int real = sourceModel()->columnCount(QModelIndex());
        return sourceModel()->index(proxyIndex.row(),
                                    qMin(proxyIndex.column(), real - 1));
    }

    QModelIndex mapFromSource(const QModelIndex &sourceIndex) const override
    {
        if (!sourceIndex.isValid())
            return {};
        return createIndex(sourceIndex.row(), sourceIndex.column());
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || !sourceModel())
            return {};
        const int real = sourceModel()->columnCount(QModelIndex());
        if (index.column() < real)
            return sourceModel()->data(mapToSource(index), role);
        if (role != Qt::DisplayRole)
            return {};

        const KFileItem item = itemForWrapperIndex(index);
        if (item.isNull())
            return {};
        return index.column() == DirectoryModel::CreationTime
            ? QVariant(item.time(KFileItem::CreationTime))
            : QVariant(item.time(KFileItem::AccessTime));
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
            // KDirModel calls this one just "Date"; Win7's header names the
            // whole thing, as its column menu here already did
            if (section == DirectoryModel::ModifiedTime)
                return tr("Date modified");
            if (section == DirectoryModel::CreationTime)
                return tr("Date created");
            if (section == DirectoryModel::AccessTime)
                return tr("Date accessed");
        }
        if (sourceModel() && section < sourceModel()->columnCount(QModelIndex()))
            return sourceModel()->headerData(section, orientation, role);
        return QAbstractProxyModel::headerData(section, orientation, role);
    }

    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        if (!index.isValid() || !sourceModel())
            return Qt::NoItemFlags;
        return sourceModel()->flags(mapToSource(index));
    }

    // The item behind a wrapper index, whose column may be a virtual one
    KFileItem itemForWrapperIndex(const QModelIndex &index) const
    {
        auto *dirModel = qobject_cast<KDirModel *>(sourceModel());
        if (!dirModel || !index.isValid())
            return {};
        return dirModel->itemForIndex(dirModel->index(index.row(),
                                                      DirectoryModel::Name));
    }

private:
    int realColumnCount() const
    {
        return sourceModel() ? sourceModel()->columnCount(QModelIndex()) : 0;
    }
};

// Win7 prints the name in black and every other column in grey, done on the
// model rather than a delegate, which would owe the whole item's painting in
// order to change one colour
class Win7ColumnProxy : public KDirSortFilterProxyModel {
public:
    explicit Win7ColumnProxy(QObject *parent = nullptr)
        : KDirSortFilterProxyModel(parent)
        , m_columns(defaultColumns())
    {
        m_nonEmptyFolderIcon.addFile(QStringLiteral(":/win7-icons/non-empty-folder-16.png"), QSize(16, 16));
        m_nonEmptyFolderIcon.addFile(QStringLiteral(":/win7-icons/non-empty-folder-32.png"), QSize(32, 32));
        m_nonEmptyFolderIcon.addFile(QStringLiteral(":/win7-icons/non-empty-folder-48.png"), QSize(48, 48));
        m_nonEmptyFolderIcon.addFile(QStringLiteral(":/win7-icons/non-empty-folder-256.png"), QSize(256, 256));

        // Opening a folder or refreshing one resets the model, which is when
        // the folders shown may have gained or lost what is in them, or had
        // a .directory icon written into them
        connect(this, &QAbstractItemModel::modelAboutToBeReset,
                this, &Win7ColumnProxy::clearFolderIcons);
        m_iconTimer.setSingleShot(true);
        connect(&m_iconTimer, &QTimer::timeout, this, &Win7ColumnProxy::scanFolderIcons);

        // From the clipboard rather than our own cut, since another file
        // manager's cut has to ghost these items too
        connect(QApplication::clipboard(), &QClipboard::dataChanged,
                this, &Win7ColumnProxy::refreshCutItems);
        refreshCutItems();
    }

    QList<int> columns() const { return m_columns; }

    void attach(VirtualColumnsProxy *source)
    {
        // These handlers must run before the sorting proxy sees each change.
        // Appending another batch preserves all previously computed names.
        connect(source, &QAbstractItemModel::rowsInserted, this,
                [this](const QModelIndex &, int first, int) {
            if (first < m_names.size())
                m_names.resize(first);
        });
        connect(source, &QAbstractItemModel::rowsRemoved, this,
                [this](const QModelIndex &, int first, int) {
            if (first < m_names.size())
                m_names.resize(first);
        });
        connect(source, &QAbstractItemModel::modelReset, this, [this] { m_names = {}; });
        connect(source, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex &first, const QModelIndex &last, const QList<int> &roles) {
            if (!roles.isEmpty() && !roles.contains(Qt::DisplayRole)
                && !roles.contains(KDirModel::FileItemRole))
                return;
            for (int row = first.row(); row <= last.row() && row < m_names.size(); ++row)
                m_names[row] = {};
        });
        setSourceModel(source);
    }

    void refreshNames()
    {
        m_names.clear();
        invalidate();
    }

    void clearFolderIcons()
    {
        ++m_iconGeneration;
        m_iconTimer.stop();
        m_pendingFolders.clear();
        m_folderIcons.clear();
    }

    void setColumns(const QList<int> &sourceColumns)
    {
        QList<int> wanted = sourceColumns;
        if (!wanted.contains(DirectoryModel::Name))
            wanted.prepend(DirectoryModel::Name);
        std::sort(wanted.begin(), wanted.end());
        if (wanted == m_columns)
            return;

        // Structural, since without the surrounding pair the views go on
        // addressing columns that no longer exist
        beginResetModel();
        m_columns = wanted;
        endResetModel();
    }

    void setGitChanges(const QHash<QString, int> &states)
    {
        if (m_gitStates == states)
            return;
        m_gitStates = states;
        if (rowCount() > 0)
            Q_EMIT dataChanged(index(0, 0), index(rowCount() - 1, 0), {Qt::DecorationRole});
    }

    // Renumbered in source order, which the column lookup relies on
    bool filterAcceptsColumn(int sourceColumn, const QModelIndex &) const override
    {
        return m_columns.contains(sourceColumn);
    }

    // Drops the directories friendly mode hides rather than renames, and
    // showing hidden files brings them back
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        // The search box supplies a literal substring. Reuse the sort key
        // when it is the original name, otherwise search the full filename
        // so a hidden extension is still searchable.
        if (!m_nameFilter.isEmpty()) {
            const auto *key = sourceRow < m_names.size() ? &m_names.at(sourceRow) : nullptr;
            const QString name = key && key->original
                ? key->text
                : sourceModel()->index(sourceRow, DirectoryModel::Name, sourceParent).data().toString();
            if (!name.contains(m_nameFilter, Qt::CaseInsensitive))
                return false;
        }
        KDirModel *model = Branding::windowsFriendlyMode() ? dirModel() : nullptr;
        const bool hideSystem = model && !model->dirLister()->showHiddenFiles();
        if (!hideSystem && !m_itemFilter)
            return true;
        const KFileItem item = fileItem(sourceModel()->index(
            sourceRow, DirectoryModel::Name, sourceParent));
        if (hideSystem && Branding::isSystemFolder(item.url().toLocalFile()))
            return false;
        return !m_itemFilter || (!item.isNull() && m_itemFilter(item));
    }

    void setFilter(const QString &name, std::function<bool(const KFileItem &)> filter)
    {
        if (name == m_nameFilter && !m_itemFilter && !filter)
            return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
#endif
        m_nameFilter = name;
        m_itemFilter = std::move(filter);
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(Direction::Rows);
#else
        invalidateRowsFilter();
#endif
    }

    // Folders go before files here, since the base class does that inside
    // this same function, so it never got the chance once the name compare
    // below returned first. Left unflipped for a descending sort, so the whole
    // list reverses and folders end up last, as Win7 has them
    //
    // Names are compared as displayed, or the rows come out alphabetical by
    // their real names and nonsense on screen
    bool subSortLessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        if (left.column() == KDirModel::Name) {
            // Resolve each displayed name once per listing. Filtering and
            // reversing the sort leave the source rows in place.
            if (qMax(left.row(), right.row()) >= m_names.size())
                m_names.resize(sourceModel()->rowCount());
            const NameKey &a = nameKey(left);
            const NameKey &b = nameKey(right);
            if (a.directory != b.directory && sortFoldersFirst())
                return a.directory;
            const int order = QString::compare(a.text, b.text, Qt::CaseInsensitive);
            if (order != 0)
                return order < 0;
            return KDirSortFilterProxyModel::subSortLessThan(left, right);
        }

        const KFileItem leftItem = fileItem(left);
        const KFileItem rightItem = fileItem(right);
        const bool bothItems = !leftItem.isNull() && !rightItem.isNull();

        const bool oneIsFolder = bothItems && leftItem.isDir() != rightItem.isDir();
        if (oneIsFolder && sortFoldersFirst())
            return leftItem.isDir();

        return KDirSortFilterProxyModel::subSortLessThan(left, right);
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        // Style, alignment, accessibility and other unmodified roles need
        // neither a second proxy mapping nor a file item lookup.
        if (!index.isValid() || (role != Qt::DisplayRole && role != Qt::ToolTipRole
                                 && role != Qt::ForegroundRole && role != Qt::DecorationRole))
            return KDirSortFilterProxyModel::data(index, role);

        const int column = m_columns.value(index.column(), -1);
        if (role == Qt::ForegroundRole) {
            if (column == DirectoryModel::Name)
                return KDirSortFilterProxyModel::data(index, role);
            return QBrush(Aero::Palette::rgb(Aero::Palette::MutedText));
        }
        if ((role == Qt::DecorationRole && column != DirectoryModel::Name)
            || (role == Qt::DisplayRole && column >= DirectoryModel::Permissions
                && column <= DirectoryModel::Group))
            return KDirSortFilterProxyModel::data(index, role);

        const KFileItem item = fileItem(mapToSource(index));

        // Hidden entries and entries cut to the clipboard are ghosted, and
        // only the icon fades
        if (role == Qt::DecorationRole && column == DirectoryModel::Name
            && !item.isNull()) {
            const bool cut = isCut(item);
            const bool ghosted = item.isHidden() || (Branding::windowsFriendlyMode()
                && Branding::isSystemFolder(item.url().toLocalFile()));
            const bool faded = cut || ghosted;
            const FolderIcon folder = folderIcon(item);
            const int gitState = gitStateFor(item);

            if (faded || folder.hasContents || !folder.custom.isEmpty() || gitState != 0) {
                // The model's own icon unless the folder swaps it, so the
                // emblems it carries, a link's arrow among them, survive
                const QVariant base = KDirSortFilterProxyModel::data(index, role);
                QIcon icon = qvariant_cast<QIcon>(base);
                if (!folder.custom.isEmpty())
                    icon = QIcon::fromTheme(folder.custom, icon);
                else if (folder.hasContents)
                    icon = m_nonEmptyFolderIcon;

                if (!icon.isNull() && faded) {
                    const qreal opacity = cut ? kCutIconOpacity : kHiddenIconOpacity;
                    icon = fadedIcon(icon, opacity, cut);
                }
                if (!icon.isNull() && gitState != 0)
                    icon = badgedIcon(icon, gitState);
                if (!icon.isNull())
                    return icon;
            }
        }

        if (role == Qt::DisplayRole && !item.isNull()) {
            switch (column) {
            case DirectoryModel::ModifiedTime:
                return formatTimestamp(item.time(KFileItem::ModificationTime));

            case DirectoryModel::CreationTime:
                return formatTimestamp(item.time(KFileItem::CreationTime));

            case DirectoryModel::AccessTime:
                return formatTimestamp(item.time(KFileItem::AccessTime));

            // Blank for folders, as in Win7, since the model reports only the
            // directory's own size and the real figure needs a tree walk.
            // Written as Win7 writes it ("1.30 MB"), not KIO's MiB, the same
            // words the Computer page and details pane already use; sorting
            // reads the source's own value and is untouched
            case DirectoryModel::Size:
                if (item.isDir())
                    return QString();
                return Win7Format::byteSize(item.size());

            // Only the displayed string changes, the item's location being
            // left untouched
            case DirectoryModel::Name:
                return displayName(item);

            case DirectoryModel::Type:
                if (item.isDir() && !item.isLink())
                    return tr("File folder");
                break;

            default:
                break;
            }
        }

        // Win7's infotip, which is what the icon views have instead of columns
        if (role == Qt::ToolTipRole && !item.isNull())
            return infoTip(item);

        return KDirSortFilterProxyModel::data(index, role);
    }

private:
    struct NameKey {
        QString text;
        bool directory = false;
        bool original = false;
    };

    const NameKey &nameKey(const QModelIndex &index) const
    {
        NameKey &key = m_names[index.row()];
        if (key.text.isNull()) {
            const KFileItem item = fileItem(index);
            key.directory = item.isDir();
            key.text = displayName(item);
            key.original = (key.text == item.text());
        }
        return key;
    }

    // The KDirModel under the virtual columns proxy, for the lister checks
    KDirModel *dirModel() const
    {
        QAbstractItemModel *model = sourceModel();
        // dynamic_cast rather than qobject_cast: the class lives in this
        // file, with no moc header of its own
        if (auto *virtualModel = dynamic_cast<VirtualColumnsProxy *>(model))
            model = virtualModel->sourceModel();
        return qobject_cast<KDirModel *>(model);
    }

    KFileItem fileItem(const QModelIndex &sourceIndex) const
    {
        if (!sourceIndex.isValid())
            return KFileItem();
        if (auto *virtualModel = dynamic_cast<VirtualColumnsProxy *>(sourceModel()))
            return virtualModel->itemForWrapperIndex(sourceIndex);
        auto *model = dirModel();
        return model ? model->itemForIndex(sourceIndex) : KFileItem();
    }

    QString displayName(const KFileItem &item) const
    {
        QString name = item.text();

        if (Branding::windowsFriendlyMode() && item.isDir()) {
            const QString mapped = Branding::folderName(item.url().toLocalFile());
            if (!mapped.isEmpty())
                return mapped;   // a renamed system folder has no extension to hide
        }

        if (Settings::hideKnownExtensions() && !item.isDir()) {
            // Known means the desktop can name the type, and stripping an
            // unrecognised suffix would hide the only clue to what it is
            static const QString unknown =
                QMimeDatabase().mimeTypeForName(QStringLiteral("application/octet-stream")).name();
            const int dot = name.indexOf(QLatin1Char('.'));
            if (dot > 0 && dot < name.length() - 1) {
                const QString mime = item.mimetype();
                if (!mime.isEmpty() && mime != unknown)
                    name.truncate(dot);
            }
        }
        return name;
    }

    QString infoTip(const KFileItem &item) const
    {
        QStringList lines;
        lines << displayName(item);
        const QString type = item.isDir() ? tr("File folder") : item.mimeComment();
        if (!type.isEmpty())
            lines << QStringLiteral("Type: %1").arg(type);
        const QString when = formatTimestamp(item.time(KFileItem::ModificationTime));
        if (!when.isEmpty())
            lines << QStringLiteral("Date modified: %1").arg(when);
        const QString created = formatTimestamp(item.time(KFileItem::CreationTime));
        if (!created.isEmpty())
            lines << QStringLiteral("Date created: %1").arg(created);
        const QString accessed = formatTimestamp(item.time(KFileItem::AccessTime));
        if (!accessed.isEmpty())
            lines << QStringLiteral("Date accessed: %1").arg(accessed);
        if (!item.isDir())
            lines << QStringLiteral("Size: %1").arg(Win7Format::byteSize(item.size()));
        return lines.join(QLatin1Char('\n'));
    }

    bool isCut(const KFileItem &item) const
    {
        return !m_cutUrls.isEmpty() && m_cutUrls.contains(item.url());
    }

    void refreshCutItems()
    {
        QSet<QUrl> urls;
        const QMimeData *mimeData = QApplication::clipboard()->mimeData();
        if (mimeData && KIO::isClipboardDataCut(mimeData)) {
            const QList<QUrl> cut = KUrlMimeData::urlsFromMimeData(mimeData);
            urls = QSet<QUrl>(cut.begin(), cut.end());
        }
        if (urls == m_cutUrls)
            return;
        m_cutUrls = urls;

        // Only the name column carries an icon.
        if (rowCount() > 0) {
            const QModelIndex topLeft = index(0, 0);
            const QModelIndex bottomRight = index(rowCount() - 1, 0);
            Q_EMIT dataChanged(topLeft, bottomRight, {Qt::DecorationRole});
        }
    }

    FolderIcon folderIcon(const KFileItem &item) const
    {
        if (!item.isDir() || item.isLink())
            return {};
        const QUrl url = item.url();
        if (!url.isLocalFile())
            return {};
        const auto cached = m_folderIcons.constFind(url);
        if (cached != m_folderIcons.constEnd())
            return cached.value();

        // Keep XDG folders recognisable even with a generic KIO icon.
        // Cache the initial choice to deduplicate requests during the scan.
        FolderIcon initial;
        const QString special = FolderIcons::specialName(url);
        if (!special.isEmpty() && QIcon::hasThemeIcon(special))
            initial.custom = special;
        m_folderIcons.insert(url, initial);
#if KIO_VERSION >= QT_VERSION_CHECK(6, 32, 0)
        const bool remote = item.isOnRemoteStorage();
#else
        const bool remote = item.isSlow();
#endif
        if (!remote) {
            m_pendingFolders.append(url);
            if (!m_scanningIcons && !m_iconTimer.isActive())
                m_iconTimer.start(0);
        }
        return initial;
    }

    void scanFolderIcons()
    {
        if (m_pendingFolders.isEmpty() || m_scanningIcons)
            return;

        // One small batch at a time per window. Prefer the latest requests
        // while scrolling and discard obsolete work when changing folders.
        QList<QUrl> batch;
        while (!m_pendingFolders.isEmpty() && batch.size() < 32)
            batch.append(m_pendingFolders.takeLast());

        m_scanningIcons = true;
        auto *watcher = new QFutureWatcher<QList<FolderIcon>>(this);
        connect(watcher, &QFutureWatcher<QList<FolderIcon>>::finished, this,
                [this, watcher, batch, generation = m_iconGeneration] {
            watcher->deleteLater();
            const QList<FolderIcon> icons = watcher->result();
            auto *source = dynamic_cast<VirtualColumnsProxy *>(sourceModel());
            KDirModel *model = dirModel();
            for (int i = 0; i < batch.size(); ++i) {
                if (!source || !model || generation != m_iconGeneration)
                    break;
                const QUrl &url = batch.at(i);
                const FolderIcon &icon = icons.at(i);
                if (icon.custom.isEmpty() && !icon.hasContents)
                    continue;

                // Resolve the row again in case it moved or was filtered out.
                const QModelIndex row = model->indexForUrl(url);
                if (!row.isValid())
                    continue;
                if (icon.hasContents) {
                    if (!m_folderIcons.value(url).custom.isEmpty())
                        continue;
                    const QString name = model->itemForIndex(row).iconName();
                    if (name != QLatin1String("inode-directory") && name != QLatin1String("folder"))
                        continue; // special folders keep their own artwork
                }
                m_folderIcons.insert(url, icon);
                const QModelIndex cell = mapFromSource(source->mapFromSource(row));
                if (cell.isValid())
                    Q_EMIT dataChanged(cell, cell, {Qt::DecorationRole});
            }
            m_scanningIcons = false;
            scanFolderIcons();
        });
        watcher->setFuture(QtConcurrent::run([batch] {
            QList<FolderIcon> icons;
            icons.reserve(batch.size());
            for (const QUrl &url : batch)
                icons.append(readFolderIcon(url));
            return icons;
        }));
    }

    // 1 changed, 2 staged, 3 untracked, 0 clean; a folder badges 1 when
    // anything under it has changed
    int gitStateFor(const KFileItem &item) const
    {
        if (m_gitStates.isEmpty() || !item.url().isLocalFile())
            return 0;
        return m_gitStates.value(item.name(), 0);
    }

    // The icon with a small status dot at its lower right: orange for a
    // working-tree change, green for staged, hollow grey for untracked.
    // Cached per source icon and state, like fadedIcon below
    QIcon badgedIcon(const QIcon &source, int state) const
    {
        const QString key = QStringLiteral("git:%1:%2").arg(state).arg(source.cacheKey());
        const auto cached = m_badgedIcons.constFind(key);
        if (cached != m_badgedIcons.constEnd())
            return cached.value();

        QColor fill;
        if (state == 2)
            fill = QColor(0x3D, 0xA3, 0x3D);
        else if (state == 3)
            fill = QColor(0xFF, 0xFF, 0xFF);
        else
            fill = QColor(0xE8, 0x9C, 0x2E);

        QIcon badged;
        for (int size : {16, 22, 24, 32, 48, 64, 96, 128, 256}) {
            const QPixmap original = source.pixmap(size, size);
            if (original.isNull())
                continue;

            QPixmap pixmap = original;
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing, true);
            const int diameter = qMax(7, size / 3);
            const QRect dot(pixmap.width() - diameter - 1,
                            pixmap.height() - diameter - 1, diameter, diameter);
            painter.setPen(QPen(QColor(0xFF, 0xFF, 0xFF), 1));
            painter.setBrush(fill);
            painter.drawEllipse(dot);
            painter.end();

            badged.addPixmap(pixmap);
        }

        if (m_badgedIcons.size() >= kMaxFadedIcons)
            m_badgedIcons.clear();
        m_badgedIcons.insert(key, badged);
        return badged;
    }

    // The cache is a requirement rather than an optimisation, this running for
    // every visible cell on every repaint, and it is keyed on the icon's own
    // contents rather than its name, which is shared by every file of a MIME
    // type and with previews on gave every ghosted photo the same picture
    QIcon fadedIcon(const QIcon &source, qreal opacity, bool cut) const
    {
        const QString prefix = cut ? QStringLiteral("cut:") : QStringLiteral("hidden:");
        const QString key = prefix + QString::number(source.cacheKey());
        const auto cached = m_fadedIcons.constFind(key);
        if (cached != m_fadedIcons.constEnd())
            return cached.value();

        QIcon faded;
        // The available sizes come back empty for scalable themes
        for (int size : {16, 22, 24, 32, 48, 64, 96, 128, 256}) {
            const QPixmap original = source.pixmap(size, size);
            if (original.isNull())
                continue;

            QPixmap ghost(original.size());
            ghost.setDevicePixelRatio(original.devicePixelRatio());
            ghost.fill(Qt::transparent);

            QPainter painter(&ghost);
            painter.setOpacity(opacity);
            painter.drawPixmap(0, 0, original);
            painter.end();

            faded.addPixmap(ghost);
        }

        // A key is one icon rather than one MIME type, so a folder of
        // thumbnails would otherwise keep an entry per file, and it is dropped
        // wholesale since what is on screen is rebuilt on the next repaint
        if (m_fadedIcons.size() >= kMaxFadedIcons)
            m_fadedIcons.clear();

        m_fadedIcons.insert(key, faded);
        return faded;
    }

    QList<int> m_columns;
    mutable QList<NameKey> m_names;
    QString m_nameFilter;
    std::function<bool(const KFileItem &)> m_itemFilter;
    QSet<QUrl> m_cutUrls;
    mutable QHash<QString, QIcon> m_fadedIcons;
    QIcon m_nonEmptyFolderIcon;
    mutable QHash<QUrl, FolderIcon> m_folderIcons;
    mutable QList<QUrl> m_pendingFolders;
    mutable QTimer m_iconTimer;
    quint64 m_iconGeneration = 0;
    bool m_scanningIcons = false;
    QHash<QString, int> m_gitStates;
    mutable QHash<QString, QIcon> m_badgedIcons;
};

DirectoryModel::DirectoryModel(QObject *parent)
    : QObject(parent)
    , m_dirModel(new KDirModel(this))
    , m_virtual(new VirtualColumnsProxy(this))
    , m_proxy(new Win7ColumnProxy(this))
{
    m_virtual->setSourceModel(m_dirModel);
    m_proxy->attach(m_virtual);
    m_proxy->setSortFoldersFirst(true);
    // Win7 ignores case when sorting
    m_proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_proxy->sort(KDirModel::Name, Qt::AscendingOrder);

    // The model disables drops by default, and this only advertises the rows
    // as targets, the drop itself belonging to the view
    m_dirModel->setDropsAllowed(KDirModel::DropOnDirectory);

    KDirLister *lister = m_dirModel->dirLister();
    lister->setShowHiddenFiles(Settings::showHiddenFiles());
    lister->setAutoErrorHandlingEnabled(false);   // we surface errors ourselves

    connect(lister, &KCoreDirLister::started, this, &DirectoryModel::loadingStarted);
    connect(lister, &KCoreDirLister::completed, this, &DirectoryModel::loadingFinished);
    connect(lister, &KCoreDirLister::completed, this,
            [this] { refreshGitStatus(); });
    connect(lister, &KCoreDirLister::percent, this, &DirectoryModel::loadingProgress);
    connect(lister, &KCoreDirLister::jobError, this, [this](KIO::Job *job) {
        // The failing job names the directory it was reading, which is not
        // always the lister's own
        QUrl url;
        if (auto *simple = qobject_cast<KIO::SimpleJob *>(job))
            url = simple->url();
        if (!url.isValid())
            url = m_dirModel->dirLister()->url();
        Q_EMIT errorOccurred(job->error(), job->errorString(), url);
    });
    connect(lister, &KCoreDirLister::itemsAdded, this, &DirectoryModel::itemsAdded);
    // After KDirModel's own handling, connected when it was made, so the
    // model already has the new names when this goes out
    connect(lister, &KCoreDirLister::refreshItems, this,
            [this](const QList<QPair<KFileItem, KFileItem>> &entries) {
        QList<QUrl> urls;
        for (const auto &entry : entries) {
            const bool renamed = entry.first.url() != entry.second.url();
            if (renamed)
                urls.append(entry.second.url());
        }
        if (!urls.isEmpty())
            Q_EMIT itemsRenamed(urls);
    });
}

QAbstractItemModel *DirectoryModel::model() const
{
    return m_proxy;
}

void DirectoryModel::setUrl(const QUrl &url)
{
    if (url.isValid()) {
        // The last folder's badges have no business on this one's rows
        cancelGitStatus();
        m_proxy->setGitChanges({});
        m_proxy->clearFolderIcons();
        m_dirModel->openUrl(url);
    }
}

void DirectoryModel::cancelGitStatus()
{
    ++m_gitGeneration;
    if (m_gitProcess) {
        QProcess *old = m_gitProcess;
        m_gitProcess = nullptr;
        old->kill();
        old->deleteLater();
    }
}

void DirectoryModel::refreshGitStatus()
{
    cancelGitStatus();
    const QUrl current = url();
    if (!current.isLocalFile())
        return;

    // Probing every parent for .git can block on mounted filesystems.
    const QString folder = QDir::cleanPath(current.toLocalFile());
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this,
            [this, watcher, folder, generation = m_gitGeneration] {
        watcher->deleteLater();
        if (generation != m_gitGeneration)
            return;
        const QString root = watcher->result();
        if (root.isEmpty())
            m_proxy->setGitChanges({});
        else
            startGitStatus(folder, root);
    });
    watcher->setFuture(QtConcurrent::run(repositoryRoot, folder));
}

void DirectoryModel::startGitStatus(const QString &folder, const QString &root, bool expand)
{
    const QByteArray prefix = folder == root ? QByteArray()
        : (QDir(root).relativeFilePath(folder) + QLatin1Char('/')).toUtf8();
    auto *process = new QProcess(this);
    m_gitProcess = process;
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_gitProcess == process) {
            m_gitProcess = nullptr;
            process->deleteLater();
            m_proxy->setGitChanges({});
        }
    });
    connect(process, &QProcess::finished, this,
            [this, process, prefix, folder, root, expand](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        if (m_gitProcess != process)
            return;
        m_gitProcess = nullptr;
        QHash<QString, int> states;
        if (code == 0 && status == QProcess::NormalExit) {
            const QByteArray data = process->readAllStandardOutput();
            const std::string_view records(data.constData(), data.size());
            const std::string_view base(prefix.constData(), prefix.size());
            if (!expand && GitStatus::collapsedFolder(records, base)) {
                startGitStatus(folder, root, true);
                return;
            }
            GitStatus::forEachChild(records, base, [&states](std::string_view name, int state) {
                states.insert(QString::fromUtf8(name.data(), name.size()), state);
            });
        }
        m_proxy->setGitChanges(states);
    });
    // Restrict the pathspec to this folder. Collapsing untracked trees into
    // one entry each is sufficient for their folder badges.
    process->start(QStringLiteral("git"),
                   {QStringLiteral("-C"), folder, QStringLiteral("--no-optional-locks"),
                    QStringLiteral("status"), QStringLiteral("--porcelain=v1"),
                    QStringLiteral("-z"), QStringLiteral("--no-renames"),
                    expand ? QStringLiteral("--untracked-files=all")
                           : QStringLiteral("--untracked-files=normal"),
                    QStringLiteral("--"), QStringLiteral(".")});
}

QUrl DirectoryModel::url() const
{
    return m_dirModel->dirLister()->url();
}

void DirectoryModel::refresh()
{
    cancelGitStatus();
    m_proxy->clearFolderIcons();
    const QUrl current = url();
    if (current.isValid())
        m_dirModel->openUrl(current, KDirModel::Reload);
}

void DirectoryModel::setShowHiddenFiles(bool show)
{
    KDirLister *lister = m_dirModel->dirLister();
    if (lister->showHiddenFiles() == show)
        return;
    lister->setShowHiddenFiles(show);
    // The lister does not filter what it has already cached
    lister->emitChanges();
    // The proxy's filter reads this setting too
    m_proxy->invalidate();
    Settings::setShowHiddenFiles(show);
}

bool DirectoryModel::showHiddenFiles() const
{
    return m_dirModel->dirLister()->showHiddenFiles();
}

QList<int> DirectoryModel::visibleColumns() const
{
    return m_proxy->columns();
}

void DirectoryModel::setVisibleColumns(const QList<int> &sourceColumns)
{
    m_proxy->setColumns(sourceColumns);
}

void DirectoryModel::setColumnVisible(int sourceColumn, bool visible)
{
    QList<int> columns = m_proxy->columns();
    if (visible) {
        if (!columns.contains(sourceColumn))
            columns.append(sourceColumn);
    } else {
        columns.removeAll(sourceColumn);
    }
    m_proxy->setColumns(columns);
}

bool DirectoryModel::isColumnVisible(int sourceColumn) const
{
    return m_proxy->columns().contains(sourceColumn);
}

int DirectoryModel::viewColumnFor(int sourceColumn) const
{
    // The survivors stay in source order, so a column's view index is how many
    // enabled columns sort before it
    return m_proxy->columns().indexOf(sourceColumn);
}

int DirectoryModel::sourceColumnFor(int viewColumn) const
{
    const QList<int> columns = m_proxy->columns();
    if (viewColumn < 0 || viewColumn >= columns.size())
        return -1;
    return columns.at(viewColumn);
}

int DirectoryModel::sortColumn() const
{
    return sourceColumnFor(m_proxy->sortColumn());
}

Qt::SortOrder DirectoryModel::sortOrder() const
{
    return m_proxy->sortOrder();
}

void DirectoryModel::sort(int sourceColumn, Qt::SortOrder order)
{
    const int viewColumn = viewColumnFor(sourceColumn);
    if (viewColumn < 0)
        return;   // sorting by a column that is not on show has nothing to click
    m_proxy->sort(viewColumn, order);
}

void DirectoryModel::refreshDisplayNames()
{
    // Not a repaint, the names feeding the sort, so the rows have to be
    // reordered rather than merely redrawn
    m_proxy->refreshNames();
}

void DirectoryModel::setFilter(const QString &name, std::function<bool(const KFileItem &)> filter)
{
    m_proxy->setFilter(name, std::move(filter));
}

KFileItem DirectoryModel::itemForIndex(const QModelIndex &proxyIndex) const
{
    if (!proxyIndex.isValid())
        return KFileItem();
    // Through both proxies: the column proxy's source is the virtual
    // columns pass, whose source is the directory model itself
    const QModelIndex source = m_virtual->mapToSource(m_proxy->mapToSource(proxyIndex));
    return m_dirModel->itemForIndex(source);
}

QList<KFileItem> DirectoryModel::itemsForIndexes(const QModelIndexList &proxyIndexes) const
{
    QList<KFileItem> items;
    items.reserve(proxyIndexes.size());
    for (const QModelIndex &index : proxyIndexes) {
        // A row selection reports one index per column
        if (index.column() != 0)
            continue;
        const KFileItem item = itemForIndex(index);
        if (!item.isNull())
            items.append(item);
    }
    return items;
}

QModelIndex DirectoryModel::indexForUrl(const QUrl &url) const
{
    const QModelIndex sourceIndex = m_dirModel->indexForUrl(url);
    if (!sourceIndex.isValid())
        return {};
    return m_proxy->mapFromSource(m_virtual->mapFromSource(sourceIndex));
}

int DirectoryModel::rowCount() const
{
    return m_proxy->rowCount();
}
