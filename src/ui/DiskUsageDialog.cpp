#include "DiskUsageDialog.h"

#include "Assets.h"
#include "FileOps.h"
#include "Win7Format.h"
#include "aero/capacitybar.h"
#include "aero/text.h"

#include <KFileItem>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>

namespace {

// One entry of the scan: a folder's accumulated size, or a single file
struct UsageEntry {
    QString path;
    bool isDir = false;
    qint64 size = 0;
};

struct ScanResult {
    QList<UsageEntry> entries;
    qint64 total = 0;
    qint64 fileCount = 0;
    bool cancelled = false;
};

constexpr int kSizeRole = Qt::UserRole + 1;
constexpr int kPathRole = Qt::UserRole + 2;

// The walk itself, on a worker thread. Every file's size lands on each of
// its parent folders up to the scanned root, so folder rows carry their
// whole subtree, and the files themselves are listed where they live
ScanResult scanFolder(const QString &root, const std::shared_ptr<std::atomic<bool>> &stop)
{
    ScanResult result;
    const QString cleanRoot = QDir::cleanPath(root);
    QHash<QString, qint64> dirSizes;
    dirSizes.insert(cleanRoot, 0);

    QDirIterator it(cleanRoot, QDirIterator::Subdirectories);
    int seen = 0;
    while (it.hasNext()) {
        if ((++seen & 0x3FF) == 0 && *stop) {
            result.cancelled = true;
            break;
        }
        const QString path = it.next();
        const QFileInfo info(it.fileInfo());
        if (info.isDir()) {
            const QString clean = QDir::cleanPath(path);
            if (!dirSizes.contains(clean))
                dirSizes.insert(clean, 0);
            continue;
        }
        if (!info.isFile())
            continue;

        const qint64 size = info.size();
        result.total += size;
        ++result.fileCount;
        result.entries.append({path, false, size});

        QString parent = QDir::cleanPath(info.absolutePath());
        while (true) {
            dirSizes[parent] += size;
            if (parent == cleanRoot)
                break;
            const int slash = parent.lastIndexOf(QLatin1Char('/'));
            if (slash <= 0)
                break;
            parent = parent.left(slash);
        }
    }

    for (auto itDir = dirSizes.cbegin(); itDir != dirSizes.cend(); ++itDir)
        result.entries.append({itDir.key(), true, itDir.value()});
    return result;
}

// The capacity bar column: each row's share of the scanned total, drawn
// with the same artwork as a drive's
class UsageBarDelegate : public QStyledItemDelegate {
public:
    explicit UsageBarDelegate(const DiskUsageDialog *dialog, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_dialog(dialog)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        if (index.column() != 2 || m_dialog->totalSize() <= 0) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        painter->save();
        painter->setClipping(true);
        painter->setClipRect(option.rect);
        const qint64 size = index.data(kSizeRole).toLongLong();
        const int percent = int(size * 100 / m_dialog->totalSize());
        Aero::paintCapacityBar(painter, option.rect.adjusted(2, 5, -2, -5),
                               percent, Explorer::Art::capacityBar());
        painter->restore();
    }

private:
    const DiskUsageDialog *m_dialog = nullptr;
};

} // namespace

DiskUsageDialog::DiskUsageDialog(const QUrl &folder, QWidget *parent)
    : Aero::TaskDialog(parent)
    , m_folder(folder)
{
    setWindowTitle(tr("Disk Usage"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("folder")));

    contentLayout()->addWidget(Aero::label(
        tr("Size of each folder in %1, biggest first. "
           "Double-click an item to open it.")
            .arg(QDir::toNativeSeparators(folder.toLocalFile())), 9));

    m_tree = new QTreeWidget;
    Aero::setPointSize(m_tree, 9);
    m_tree->setColumnCount(3);
    m_tree->setHeaderLabels({tr("Name"), tr("Size"), tr("Share")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tree->setColumnWidth(2, 150);
    m_tree->setMinimumSize(540, 300);
    m_tree->setItemDelegate(new UsageBarDelegate(this, m_tree));
    contentLayout()->addWidget(m_tree, 1);

    m_status = Aero::label(tr("Scanning..."), 9, Aero::Palette::MutedText);
    contentLayout()->addWidget(m_status);

    auto *close = addButton(tr("Close"));
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem *item, int) {
        const QString path = item->data(0, kPathRole).toString();
        if (!path.isEmpty())
            FileOps::openItem(KFileItem(QUrl::fromLocalFile(path)), this);
    });

    startScan();
}

DiskUsageDialog::~DiskUsageDialog()
{
    *m_stop = true;
}

void DiskUsageDialog::startScan()
{
    if (!m_folder.isLocalFile()) {
        m_status->setText(tr("Disk usage is available for local folders only."));
        return;
    }

    const QString root = m_folder.toLocalFile();
    const std::shared_ptr<std::atomic<bool>> stop = m_stop;
    auto *watcher = new QFutureWatcher<ScanResult>(this);
    // The entries ride in a member through the watcher result instead of a
    // second allocation: the tree is built when the walk lands, and a
    // dialog closed mid-walk simply never builds it
    connect(watcher, &QFutureWatcher<ScanResult>::finished, this,
            [this, watcher] {
        ScanResult result = watcher->result();
        watcher->deleteLater();
        if (m_cancelled)
            return;
        m_total = result.total;

        // Build the items deepest folder first under its parent, every
        // level sorted biggest first
        QHash<QString, QTreeWidgetItem *> folders;
        auto *rootItem = new QTreeWidgetItem(m_tree);
        folders.insert(QDir::cleanPath(m_folder.toLocalFile()), rootItem);

        std::sort(result.entries.begin(), result.entries.end(),
                  [](const UsageEntry &a, const UsageEntry &b) {
                      if (a.isDir != b.isDir)
                          return a.isDir;
                      return a.size > b.size;
                  });
        for (const UsageEntry &entry : result.entries) {
            const QString parentPath = entry.isDir
                ? QFileInfo(entry.path).absolutePath()
                : QFileInfo(entry.path).absolutePath();
            QTreeWidgetItem *parentItem = folders.value(QDir::cleanPath(parentPath));
            if (!parentItem)
                continue;
            auto *item = new QTreeWidgetItem(parentItem);
            item->setText(0, entry.isDir ? QFileInfo(entry.path).fileName()
                                         : QFileInfo(entry.path).fileName());
            item->setText(1, Win7Format::byteSize(qulonglong(entry.size)));
            item->setData(0, kSizeRole, entry.size);
            item->setData(0, kPathRole, entry.path);
            item->setIcon(0, QIcon::fromTheme(entry.isDir ? QStringLiteral("folder")
                                                         : QStringLiteral("text-x-generic")));
            if (entry.isDir)
                folders.insert(QDir::cleanPath(entry.path), item);
        }
        const QString rootName = QDir(m_folder.toLocalFile()).dirName();
        rootItem->setText(0, rootName.isEmpty() ? m_folder.toLocalFile() : rootName);
        rootItem->setText(1, Win7Format::byteSize(qulonglong(result.total)));
        rootItem->setData(0, kSizeRole, result.total);
        rootItem->setData(0, kPathRole, m_folder.toLocalFile());
        rootItem->setExpanded(true);

        const QLocale locale = QLocale::system();
        m_status->setText(result.cancelled
            ? tr("Scanning stopped.")
            : tr("%1 totaling %2.").arg(locale.toString(qulonglong(result.fileCount)),
                                        Win7Format::byteSize(qulonglong(result.total))));
        m_tree->viewport()->update();
    });
    connect(this, &QDialog::finished, this, [this] { m_cancelled = true; *m_stop = true; });
    watcher->setFuture(QtConcurrent::run([root, stop] { return scanFolder(root, stop); }));
}
