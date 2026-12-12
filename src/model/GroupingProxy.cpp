#include "GroupingProxy.h"
#include "DirectoryModel.h"

#include <KFileItem>
#include <KIO/Global>

#include <QDateTime>
#include <QFont>
#include <QHash>
#include <QTimer>

namespace {

// Win7's size buckets, in the order it lists them
struct SizeBucket {
    KIO::filesize_t limit;
    const char *title;
};

const SizeBucket kSizeBuckets[] = {
    {0,                    QT_TRANSLATE_NOOP("GroupingProxy", "Empty")},
    {10ull * 1024,         QT_TRANSLATE_NOOP("GroupingProxy", "Tiny (0 - 10 KB)")},
    {100ull * 1024,        QT_TRANSLATE_NOOP("GroupingProxy", "Small (10 - 100 KB)")},
    {1024ull * 1024,       QT_TRANSLATE_NOOP("GroupingProxy", "Medium (100 KB - 1 MB)")},
    {16ull * 1024 * 1024,  QT_TRANSLATE_NOOP("GroupingProxy", "Large (1 - 16 MB)")},
    {128ull * 1024 * 1024, QT_TRANSLATE_NOOP("GroupingProxy", "Huge (16 - 128 MB)")},
};

// A heading carries an internal id of zero and a file its heading's position
// plus one, which is what the parent lookup reads back
constexpr quintptr kGroupId = 0;

} // namespace

GroupingProxy::GroupingProxy(DirectoryModel *model, QObject *parent)
    : QAbstractProxyModel(parent)
    , m_model(model)
    , m_rebuildTimer(new QTimer(this))
{
    // Long enough to swallow a burst of source changes
    m_rebuildTimer->setSingleShot(true);
    m_rebuildTimer->setInterval(30);
    connect(m_rebuildTimer, &QTimer::timeout, this, &GroupingProxy::rebuild);
}

void GroupingProxy::scheduleRebuild()
{
    if (m_groupColumn >= 0)
        m_rebuildTimer->start();
}

void GroupingProxy::ensureCurrent()
{
    // Restoring a tab can precede the coalesced listing update.
    if (m_rebuildTimer->isActive()) {
        m_rebuildTimer->stop();
        rebuild();
    }
}

void GroupingProxy::setSourceModel(QAbstractItemModel *sourceModel)
{
    if (QAbstractItemModel *old = QAbstractProxyModel::sourceModel())
        old->disconnect(this);

    QAbstractProxyModel::setSourceModel(sourceModel);

    if (sourceModel) {
        connect(sourceModel, &QAbstractItemModel::modelReset,
                this, &GroupingProxy::scheduleRebuild);
        connect(sourceModel, &QAbstractItemModel::rowsInserted,
                this, &GroupingProxy::scheduleRebuild);
        connect(sourceModel, &QAbstractItemModel::rowsRemoved,
                this, &GroupingProxy::scheduleRebuild);
        connect(sourceModel, &QAbstractItemModel::layoutChanged,
                this, &GroupingProxy::scheduleRebuild);

        // Keep selections during thumbnail updates. A folder-wide change
        // (clipboard or Git badges) needs just one notification per group.
        connect(sourceModel, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex &topLeft, const QModelIndex &bottomRight,
                       const QList<int> &roles) {
            QAbstractItemModel *source = this->sourceModel();
            if (!source || m_groupColumn < 0)
                return;
            if (topLeft.row() == 0 && bottomRight.row() + 1 == source->rowCount()) {
                for (int group = 0; group < m_groups.size(); ++group) {
                    const QModelIndex heading = index(group, 0);
                    Q_EMIT dataChanged(index(0, topLeft.column(), heading),
                                       index(rowCount(heading) - 1, bottomRight.column(), heading),
                                       roles);
                }
                return;
            }
            for (int row = topLeft.row(); row <= bottomRight.row(); ++row) {
                const QModelIndex from =
                    mapFromSource(source->index(row, topLeft.column()));
                const QModelIndex to =
                    mapFromSource(source->index(row, bottomRight.column()));
                if (from.isValid() && to.isValid())
                    Q_EMIT dataChanged(from, to, roles);
            }
        });
    }

    rebuild();
}

void GroupingProxy::setGroupColumn(int sourceColumn)
{
    if (m_groupColumn == sourceColumn)
        return;
    m_groupColumn = sourceColumn;
    m_rebuildTimer->stop();
    rebuild();
}

QString GroupingProxy::groupTitleFor(int sourceRow, const QDate &today, int *rank) const
{
    *rank = 0;

    QAbstractItemModel *source = sourceModel();
    if (!source)
        return {};

    const QModelIndex sourceIndex = source->index(sourceRow, 0);
    const KFileItem item = m_model->itemForIndex(sourceIndex);
    if (item.isNull())
        return tr("Unspecified");

    switch (m_groupColumn) {
    case DirectoryModel::Type:
        // Folders group together above the file types, as they sort
        if (item.isDir()) {
            *rank = -1;
            return tr("File folder");
        }
        if (item.mimeComment().isEmpty())
            return tr("Unspecified");
        return item.mimeComment();

    case DirectoryModel::Size: {
        if (item.isDir()) {
            *rank = -1;
            return tr("File folder");
        }
        const KIO::filesize_t size = item.size();
        const int bucketCount = int(std::size(kSizeBuckets));
        for (int i = 0; i < bucketCount; ++i) {
            if (size <= kSizeBuckets[i].limit) {
                *rank = i;
                return tr(kSizeBuckets[i].title);
            }
        }
        *rank = bucketCount;
        return tr("Gigantic (> 128 MB)");
    }

    case DirectoryModel::CreationTime:
    case DirectoryModel::AccessTime:
    case DirectoryModel::ModifiedTime: {
        const KFileItem::FileTimes which =
            m_groupColumn == DirectoryModel::CreationTime ? KFileItem::CreationTime
            : m_groupColumn == DirectoryModel::AccessTime ? KFileItem::AccessTime
                                                          : KFileItem::ModificationTime;
        const QDateTime when = item.time(which);
        if (!when.isValid()) {
            *rank = 100;
            return tr("Unspecified");
        }
        const QDate date = when.date();
        const qint64 days = date.daysTo(today);
        const bool thisYear = date.year() == today.year();
        const bool thisMonth = thisYear && date.month() == today.month();

        if (days <= 0) {
            *rank = 0;
            return tr("Today");
        }
        if (days == 1) {
            *rank = 1;
            return tr("Yesterday");
        }
        if (days < 7) {
            *rank = 2;
            return tr("Earlier this week");
        }
        if (days < 14) {
            *rank = 3;
            return tr("Last week");
        }
        if (thisMonth) {
            *rank = 4;
            return tr("Earlier this month");
        }
        if (thisYear) {
            *rank = 5;
            return tr("Earlier this year");
        }
        *rank = 6;
        return tr("A long time ago");
    }

    case DirectoryModel::Name:
    default: {
        // Win7 groups names by their first character, folders included
        const QString name = sourceIndex.data(Qt::DisplayRole).toString();
        if (name.isEmpty())
            return tr("Unspecified");
        const QChar first = name.at(0).toUpper();
        if (first.isDigit()) {
            *rank = -1;
            return tr("0 - 9");
        }
        if (!first.isLetter()) {
            *rank = -2;
            return tr("Other");
        }
        return QString(first);
    }
    }
}

void GroupingProxy::rebuild()
{
    const QList<Group> groups = computeGroups();

    // Nothing moved, so no reset, which is what keeps a selection alive while a
    // folder renders its thumbnails
    if (groups == m_groups)
        return;

    beginResetModel();
    m_groups = groups;
    // Row numbers cover [0, count) without gaps. Rebuild the reverse map
    // only when something moved.
    m_rowLookup.resize(groups.isEmpty() ? 0 : sourceModel()->rowCount());
    for (int group = 0; group < groups.size(); ++group) {
        const QList<int> &rows = groups.at(group).rows;
        for (int i = 0; i < rows.size(); ++i)
            m_rowLookup[rows.at(i)] = {group, i};
    }
    endResetModel();
}

QList<GroupingProxy::Group> GroupingProxy::computeGroups() const
{
    QAbstractItemModel *source = sourceModel();
    if (!source || m_groupColumn < 0)
        return {};

    // Built in source order, so files keep the listing's sort within a group,
    // and the ranks then reorder the groups themselves
    QHash<QString, int> byTitle;
    QList<int> ranks;
    QList<Group> groups;

    const int rows = source->rowCount();
    const QDate today = QDate::currentDate();
    for (int row = 0; row < rows; ++row) {
        int rank = 0;
        const QString title = groupTitleFor(row, today, &rank);

        const auto existing = byTitle.constFind(title);
        int groupIndex;
        if (existing == byTitle.constEnd()) {
            groupIndex = groups.size();
            groups.append({title, {}});
            ranks.append(rank);
            byTitle.insert(title, groupIndex);
        } else {
            groupIndex = existing.value();
        }
        groups[groupIndex].rows.append(row);
    }

    // Stable, so groups sharing a rank keep their discovery order
    QList<int> order;
    order.reserve(groups.size());
    for (int i = 0; i < groups.size(); ++i)
        order.append(i);
    std::stable_sort(order.begin(), order.end(), [&](int left, int right) {
        return ranks.at(left) < ranks.at(right);
    });

    QList<Group> sorted;
    sorted.reserve(groups.size());
    for (int i : order)
        sorted.append(groups.at(i));
    return sorted;
}

QModelIndex GroupingProxy::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent))
        return {};

    if (!parent.isValid())
        return createIndex(row, column, kGroupId);

    if (parent.internalId() != kGroupId)
        return {};   // files have no children
    return createIndex(row, column, quintptr(parent.row() + 1));
}

QModelIndex GroupingProxy::parent(const QModelIndex &child) const
{
    if (!child.isValid() || child.internalId() == kGroupId)
        return {};
    const int group = int(child.internalId()) - 1;
    if (group < 0 || group >= m_groups.size())
        return {};
    return createIndex(group, 0, kGroupId);
}

int GroupingProxy::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid())
        return m_groups.size();
    if (parent.internalId() != kGroupId)
        return 0;                      // files have no children
    if (parent.row() < 0 || parent.row() >= m_groups.size())
        return 0;
    return m_groups.at(parent.row()).rows.size();
}

int GroupingProxy::columnCount(const QModelIndex &) const
{
    if (!sourceModel())
        return 0;
    return sourceModel()->columnCount();
}

bool GroupingProxy::isGroup(const QModelIndex &proxyIndex) const
{
    return proxyIndex.isValid() && proxyIndex.internalId() == kGroupId;
}

QModelIndex GroupingProxy::mapToSource(const QModelIndex &proxyIndex) const
{
    if (!proxyIndex.isValid() || !sourceModel())
        return {};
    // A heading is invented here and has no source row behind it
    if (proxyIndex.internalId() == kGroupId)
        return {};

    const int group = int(proxyIndex.internalId()) - 1;
    if (group < 0 || group >= m_groups.size())
        return {};
    const QList<int> &rows = m_groups.at(group).rows;
    if (proxyIndex.row() < 0 || proxyIndex.row() >= rows.size())
        return {};

    return sourceModel()->index(rows.at(proxyIndex.row()), proxyIndex.column());
}

QModelIndex GroupingProxy::mapFromSource(const QModelIndex &sourceIndex) const
{
    if (!sourceIndex.isValid())
        return {};
    if (sourceIndex.row() >= m_rowLookup.size())
        return {};

    const RowPosition position = m_rowLookup.at(sourceIndex.row());
    return createIndex(position.indexInGroup, sourceIndex.column(),
                       quintptr(position.group + 1));
}

QVariant GroupingProxy::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};

    if (index.internalId() == kGroupId) {
        if (index.row() < 0 || index.row() >= m_groups.size())
            return {};
        const Group &group = m_groups.at(index.row());

        switch (role) {
        case Qt::DisplayRole:
            if (index.column() != 0)
                return {};
            return QStringLiteral("%1 (%2)").arg(group.title).arg(group.rows.size());
        case Qt::FontRole: {
            QFont font;
            font.setBold(true);
            return font;
        }
        default:
            return {};
        }
    }

    return QAbstractProxyModel::data(index, role);
}

QVariant GroupingProxy::headerData(int section, Qt::Orientation orientation,
                                   int role) const
{
    if (!sourceModel())
        return {};
    return sourceModel()->headerData(section, orientation, role);
}

Qt::ItemFlags GroupingProxy::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;

    // Not selectable, there being nothing behind a heading for Delete
    if (index.internalId() == kGroupId)
        return Qt::ItemIsEnabled;

    return QAbstractProxyModel::flags(index);
}
