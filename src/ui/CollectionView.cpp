#include "CollectionView.h"
#include "FileDrag.h"

#include "FolderIcons.h"
#include "Gallery.h"
#include "Locations.h"
#include "Settings.h"
#include "aero/icons.h"
#include "aero/palette.h"
#include "aero/text.h"

#include <KIO/PreviewJob>
#include <QAbstractListModel>
#include <QApplication>
#include <QShortcut>
#include <QScrollBar>
#include <QCache>
#include <QComboBox>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMimeDatabase>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrentRun>

namespace {
constexpr int kThumbnail = 144;
constexpr int kRecentRole = Qt::UserRole + 1;

QString displayName(const QFileInfo &info)
{
    if (info.isRoot())
        return info.absoluteFilePath();
    if (Settings::hideKnownExtensions() && info.isFile() && !info.completeBaseName().isEmpty()
        && !QMimeDatabase().mimeTypeForFile(info, QMimeDatabase::MatchExtension).isDefault())
        return info.completeBaseName();
    return info.fileName();
}

QList<QUrl> selectionUrls(QAbstractItemView *view)
{
    QList<QUrl> urls;
    QSet<QUrl> seen;
    for (const QModelIndex &row : view->selectionModel()->selectedRows()) {
        const auto url = row.data(Qt::UserRole).toUrl();
        if (url.isLocalFile() && !seen.contains(url)) {
            seen.insert(url);
            urls.append(url);
        }
    }
    return urls;
}

// A drag exports the underlying URLs only. A drop must never remove rows
// from Home's history or Gallery's list of sources.
template<class Base>
class CollectionSource : public FileDrag::Source<Base> {
protected:
    void startDrag(Qt::DropActions) override
    {
        const auto urls = selectionUrls(this);
        if (urls.isEmpty())
            return;
        auto *mime = new QMimeData;
        mime->setUrls(urls);
        this->dragItems(mime, urls.size(), Qt::CopyAction | Qt::LinkAction, Qt::CopyAction);
    }
};

class HomeTree final : public CollectionSource<QTreeWidget> {
protected:
    void drawBranches(QPainter *painter, const QRect &rect,
                      const QModelIndex &index) const override
    {
        if (index.parent().isValid())
            return;
        const QPoint center = rect.center();
        QPolygon arrow;
        if (isExpanded(index))
            arrow << QPoint(-4, -2) << QPoint(4, -2) << QPoint(0, 3);
        else
            arrow << QPoint(-2, -4) << QPoint(-2, 4) << QPoint(3, 0);
        painter->save();
        painter->setPen(Qt::NoPen);
        painter->setBrush(Aero::Palette::rgb(Aero::Palette::CrumbArrow));
        painter->drawPolygon(arrow.translated(center));
        painter->restore();
    }

    void drawRow(QPainter *painter, const QStyleOptionViewItem &option,
                 const QModelIndex &index) const override
    {
        QTreeWidget::drawRow(painter, option, index);
        if (!index.parent().isValid()) {
            const auto font = index.data(Qt::FontRole).value<QFont>();
            const int x = indentation() + QFontMetrics(font).horizontalAdvance(index.data().toString()) + 12;
            const int y = option.rect.center().y();
            painter->save();
            painter->setPen(Aero::Palette::rgb(Aero::Palette::StripRule));
            painter->drawLine(x, y, viewport()->width() - 6, y);
            painter->restore();
        }
    }
};

class PhotoGrid final : public CollectionSource<QListView> {
public:
    void setThumbnailSize(int size)
    {
        setIconSize(QSize(size, size));
        setGridSize(QSize(size + 26, size + 38));
    }

protected:
    void wheelEvent(QWheelEvent *event) override
    {
        if (event->modifiers().testFlag(Qt::ControlModifier) && event->angleDelta().y()) {
            const int step = event->angleDelta().y() > 0 ? 24 : -24;
            setThumbnailSize(qBound(72, iconSize().width() + step, 240));
            event->accept();
            return;
        }
        QListView::wheelEvent(event);
    }
};

int monthKey(const QDate &date)
{
    return date.year() * 100 + date.month();
}
}

// The list model stores paths, not a widget or a pixmap per photo. Preview
// requests originate in paint(), so measuring a large grid does no I/O.
class GalleryModel final : public QAbstractListModel {
public:
    explicit GalleryModel(QObject *parent) : QAbstractListModel(parent)
    {
        m_queue.setSingleShot(true);
        connect(&m_queue, &QTimer::timeout, this, &GalleryModel::startBatch);
    }

    ~GalleryModel() override { stopBatch(); }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_rows.size();
    }

    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        if (!index.isValid())
            return Qt::NoItemFlags;
        return QAbstractListModel::flags(index) | Qt::ItemIsDragEnabled;
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= rowCount())
            return {};
        const int id = m_rows.at(index.row());
        const auto &photo = photos.at(id);
        switch (role) {
        case Qt::DisplayRole:
            return Settings::hideKnownExtensions() ? QFileInfo(photo.path).completeBaseName()
                                                   : QFileInfo(photo.path).fileName();
        case Qt::UserRole:
            return QUrl::fromLocalFile(photo.path);
        case Qt::ToolTipRole:
            return photo.path + QLatin1Char('\n')
                + QLocale().toString(photo.modified, QLocale::ShortFormat);
        case Qt::DecorationRole:
            if (const auto *icon = m_cache.object(id))
                return *icon;
            return m_placeholder;
        }
        return {};
    }

    void filter(const QString &text, int month)
    {
        stopBatch();
        beginResetModel();
        m_rows.clear();
        for (int i = 0; i < photos.size(); ++i) {
            const auto &photo = photos.at(i);
            if ((!month || monthKey(photo.modified.date()) == month)
                && photo.path.contains(text, Qt::CaseInsensitive))
                m_rows.append(i);
        }
        endResetModel();
    }

    void clear()
    {
        stopBatch();
        beginResetModel();
        photos.clear();
        m_rows.clear();
        m_cache.clear();
        m_failed.clear();
        endResetModel();
    }

    void request(int row)
    {
        const int id = m_rows.at(row);
        if (m_cache.contains(id) || m_failed.contains(id))
            return;
        const QString &path = photos.at(id).path;
        if (!m_active.contains(path)) {
            m_pending.insert(path, row);
            if (!m_job && !m_queue.isActive())
                m_queue.start(0);
        }
    }

    void discardQueuedPreviews() { m_pending.clear(); }
    QList<Gallery::Photo> photos;

private:
    void stopBatch()
    {
        m_queue.stop();
        m_pending.clear();
        m_active.clear();
        if (m_job) {
            m_job->disconnect(this);
            m_job->kill();
            m_job = nullptr;
        }
    }

    void startBatch()
    {
        if (m_pending.isEmpty())
            return;
        KFileItemList files;
        while (!m_pending.isEmpty() && files.size() < 24) {
            auto it = m_pending.begin();
            files.append(KFileItem(QUrl::fromLocalFile(it.key())));
            m_active.insert(it.key(), it.value());
            m_pending.erase(it);
        }
        m_job = new KIO::PreviewJob(files, QSize(240, 240));
        m_job->setScaleType(KIO::PreviewJob::ScaledAndCached);
        connect(m_job, &KIO::PreviewJob::gotPreview, this,
                [this](const KFileItem &item, const QPixmap &preview) {
            const int row = m_active.value(item.url().toLocalFile(), -1);
            if (row < 0)
                return;
            // Square decoration boxes keep captions aligned for landscape and portrait images.
            const int edge = qMax(240, qMax(preview.width(), preview.height()));
            QPixmap tile = preview;
            if (preview.size() != QSize(edge, edge) || preview.devicePixelRatio() != 1) {
                tile = QPixmap(edge, edge);
                tile.fill(Qt::transparent);
                QPainter painter(&tile);
                painter.drawPixmap((edge - preview.width()) / 2, (edge - preview.height()) / 2, preview);
            }
            m_cache.insert(m_rows.at(row), new QIcon(tile), 1 + edge * edge * 4 / 1024);
            Q_EMIT dataChanged(index(row), index(row), {Qt::DecorationRole});
        });
        connect(m_job, &KJob::result, this, [this] {
            for (int row : std::as_const(m_active)) {
                if (!m_cache.contains(m_rows.at(row)))
                    m_failed.insert(m_rows.at(row));
            }
            m_active.clear();
            m_job = nullptr;
            if (!m_pending.isEmpty())
                m_queue.start(0);
        });
        m_job->start();
    }

    QList<int> m_rows;
    QIcon m_placeholder = Aero::themeIcon({"image-x-generic"});
    QCache<int, QIcon> m_cache{24 * 1024}; // KiB
    QSet<int> m_failed;
    QHash<QString, int> m_pending;
    QHash<QString, int> m_active;
    QTimer m_queue;
    KIO::PreviewJob *m_job = nullptr;
};

class PhotoDelegate final : public QStyledItemDelegate {
public:
    explicit PhotoDelegate(GalleryModel *model) : QStyledItemDelegate(model), m_model(model) {}

    void paint(QPainter *p, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        m_model->request(index.row());
        QStyledItemDelegate::paint(p, option, index);
    }

private:
    GalleryModel *m_model;
};

CollectionView::CollectionView(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 4, 6, 4);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    m_home = new HomeTree;
    m_home->setColumnCount(2);
    m_home->setHeaderLabels({tr("Name"), tr("Folder")});
    m_home->header()->resizeSection(0, 250);
    m_home->setFrameShape(QFrame::NoFrame);
    m_home->setIndentation(16);
    m_home->setIconSize(QSize(20, 20));
    m_home->setAllColumnsShowFocus(true);
    layout->addWidget(m_home);

    m_galleryTools = new QWidget;
    auto *tools = new QHBoxLayout(m_galleryTools);
    tools->setContentsMargins(4, 2, 4, 2);
    auto *manage = new QPushButton(tr("Manage folders..."));
    connect(manage, &QPushButton::clicked, this, &CollectionView::manageFolders);
    m_month = new QComboBox;
    m_month->setAccessibleName(tr("Date modified"));
    connect(m_month, &QComboBox::currentIndexChanged, this, [this] { setFilter(m_filter); });
    tools->addWidget(manage);
    tools->addStretch();
    tools->addWidget(new QLabel(tr("Date modified")));
    tools->addWidget(m_month);
    layout->addWidget(m_galleryTools);

    auto *grid = new PhotoGrid;
    m_gallery = grid;
    m_photos = new GalleryModel(this);
    m_gallery->setModel(m_photos);
    m_gallery->setItemDelegate(new PhotoDelegate(m_photos));
    m_gallery->setViewMode(QListView::IconMode);
    m_gallery->setMovement(QListView::Static);
    m_gallery->setResizeMode(QListView::Adjust);
    m_gallery->setLayoutMode(QListView::Batched);
    m_gallery->setUniformItemSizes(true);
    m_gallery->setWordWrap(false);
    grid->setThumbnailSize(kThumbnail);
    m_gallery->setFrameShape(QFrame::NoFrame);
    connect(m_gallery->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        // A fast scroll can pass thousands of files while one batch runs.
        m_photos->discardQueuedPreviews();
        m_gallery->viewport()->update();
    });
    layout->addWidget(m_gallery);
    m_message = new QLabel;
    m_message->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    m_message->setMargin(16);
    m_message->setWordWrap(true);
    layout->addWidget(m_message, 1);

    for (auto *list : {static_cast<QAbstractItemView *>(m_home),
                       static_cast<QAbstractItemView *>(m_gallery)}) {
        Aero::setPointSize(list, 9);
        list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        list->setDragDropMode(QAbstractItemView::DragOnly);
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list->selectionModel(), &QItemSelectionModel::selectionChanged,
                this, &CollectionView::selectionChanged);
        connect(list, &QWidget::customContextMenuRequested, this, [this, list](QPoint pos) {
            Q_EMIT menuRequested(list->viewport()->mapToGlobal(pos));
        });
        const auto open = [this](const QModelIndex &index) {
            const QUrl url = index.siblingAtColumn(0).data(Qt::UserRole).toUrl();
            if (url.isLocalFile())
                Q_EMIT activated(url);
        };
        connect(list, &QAbstractItemView::doubleClicked, this, [open](const QModelIndex &index) {
            if (!Settings::singleClickToOpen())
                open(index);
        });
        connect(list, &QAbstractItemView::clicked, this, [open](const QModelIndex &index) {
            if (Settings::singleClickToOpen() && QApplication::keyboardModifiers() == Qt::NoModifier)
                open(index);
        });
        for (int key : {Qt::Key_Return, Qt::Key_Enter}) {
            auto *enter = new QShortcut(QKeySequence(key), list);
            enter->setContext(Qt::WidgetShortcut);
            connect(enter, &QShortcut::activated, this, [list, open] { open(list->currentIndex()); });
        }
    }
}

CollectionView::~CollectionView()
{
    if (m_cancel)
        m_cancel->store(true);
}

QAbstractItemView *CollectionView::view() const
{
    if (m_inGallery)
        return m_gallery;
    return m_home;
}

void CollectionView::leave()
{
    if (m_cancel)
        m_cancel->store(true);
    m_cancel.reset();
    m_pending = {};
    m_photos->clear();
    m_home->clear();
}

void CollectionView::showLocation(const QUrl &url, const QList<QUrl> &folders)
{
    leave();
    m_filter.clear();
    m_count = 0;
    m_inGallery = url == Locations::gallery();
    m_galleryTools->setVisible(m_inGallery);
    m_home->setVisible(!m_inGallery);
    m_gallery->hide();
    m_message->hide();
    setFocusProxy(view());
    if (m_inGallery)
        loadGallery();
    else
        loadHome(folders);
}

void CollectionView::loadHome(const QList<QUrl> &folders)
{
    const auto group = [this](const QString &title, const QStringList &paths, bool recent = false) {
        auto *heading = new QTreeWidgetItem(m_home, {title});
        heading->setFirstColumnSpanned(true);
        heading->setForeground(0, Aero::Palette::rgb(Aero::Palette::HeadingText));
        heading->setFlags(Qt::ItemIsEnabled);
        heading->setSizeHint(0, QSize(0, 30));
        QFont font = heading->font(0);
        font.setPointSize(11);
        heading->setFont(0, font);
        for (const auto &path : paths) {
            const QFileInfo info(path);
            if (!info.exists())
                continue;
            const QUrl url = QUrl::fromLocalFile(path);
            auto *item = new QTreeWidgetItem(heading, {displayName(info), info.absolutePath()});
            item->setData(0, Qt::UserRole, url);
            item->setData(0, kRecentRole, recent);
            item->setIcon(0, FolderIcons::forItem(KFileItem(url)));
            item->setToolTip(0, path);
            item->setToolTip(1, path);
            item->setSizeHint(0, QSize(0, 26));
        }
        if (heading->childCount() == 0) {
            auto *hint = new QTreeWidgetItem(heading, {tr("No items to display.")});
            hint->setFlags(Qt::ItemIsEnabled);
            hint->setFirstColumnSpanned(true);
            hint->setForeground(0, QColor(100, 100, 100));
        }
        heading->setExpanded(true);
    };
    QStringList paths;
    for (const QUrl &folder : folders)
        paths.append(folder.toLocalFile());
    group(tr("Quick access"), paths);
    group(tr("Favorites"), Settings::favoriteFiles());
    if (Settings::rememberFiles())
        group(tr("Recent files"), Settings::recentFiles(), true);
    setFilter({});
}

void CollectionView::loadGallery()
{
    const QSignalBlocker blocker(m_month);
    m_month->clear();
    m_month->addItem(tr("All dates"), 0);
    m_message->setText(tr("Looking for pictures..."));
    m_message->show();
    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto *scan = new QFutureWatcher<QList<Gallery::Photo>>(this);
    connect(scan, &QFutureWatcherBase::finished, this, [this, scan, cancel = m_cancel] {
        scan->deleteLater();
        if (cancel->load())
            return;
        m_cancel.reset();
        m_photos->photos = scan->result();
        int previous = 0;
        for (const auto &photo : std::as_const(m_photos->photos)) {
            const auto date = photo.modified.date();
            if (const int month = monthKey(date); month != previous) {
                m_month->addItem(QLocale().toString(date, QStringLiteral("MMMM yyyy")), month);
                previous = month;
            }
        }
        const auto pending = m_pending;
        m_pending = {};
        restorePosition(pending);
    });
    const auto folders = Settings::galleryFolders();
    scan->setFuture(QtConcurrent::run([folders, cancel = m_cancel] {
        QSet<QString> extensions;
        for (const auto &format : QImageReader::supportedImageFormats())
            extensions.insert(QString::fromLatin1(format).toLower());
        return Gallery::scan(folders, extensions, *cancel);
    }));
}

void CollectionView::manageFolders()
{
    QStringList folders = Settings::galleryFolders();
    QMenu menu(this);
    auto *add = menu.addAction(tr("Include a folder..."));
    if (!folders.isEmpty())
        menu.addSeparator();
    for (const QString &path : std::as_const(folders)) {
        auto *remove = menu.addAction(tr("Remove from Gallery   %1").arg(path));
        remove->setData(path);
    }
    QAction *chosen = menu.exec(m_galleryTools->mapToGlobal(QPoint(0, m_galleryTools->height())));
    if (!chosen)
        return;
    if (chosen == add) {
        const QString path = QFileDialog::getExistingDirectory(this, tr("Include in Gallery"));
        if (path.isEmpty() || folders.contains(path))
            return;
        folders.append(path);
    } else {
        folders.removeAll(chosen->data().toString());
    }
    Settings::setGalleryFolders(folders);
    Q_EMIT foldersChanged();
}

void CollectionView::setFilter(const QString &text)
{
    m_filter = text.trimmed();
    if (m_cancel) {
        m_pending.filter = m_filter;
        return;
    }
    m_count = 0;
    if (m_inGallery) {
        m_photos->filter(m_filter, m_month->currentData().toInt());
        m_count = m_photos->rowCount();
    } else {
        for (int i = 0; i < m_home->topLevelItemCount(); ++i) {
            auto *group = m_home->topLevelItem(i);
            const int before = m_count;
            for (int j = 0; j < group->childCount(); ++j) {
                auto *child = group->child(j);
                const QString path = child->data(0, Qt::UserRole).toUrl().toLocalFile();
                const bool match = path.contains(m_filter, Qt::CaseInsensitive);
                if (!match)
                    child->setSelected(false);
                child->setHidden(!match);
                if (match && !path.isEmpty())
                    ++m_count;
            }
            group->setHidden(!m_filter.isEmpty() && before == m_count);
        }
    }
    const bool empty = m_count == 0 && (m_inGallery || !m_filter.isEmpty());
    m_message->setText(m_inGallery && m_photos->photos.isEmpty()
                       ? tr("No pictures found. Use Manage folders to include a picture folder.")
                       : tr("No items match your search."));
    m_message->setVisible(empty);
    view()->setVisible(!empty);
    Q_EMIT selectionChanged();
}

ViewPosition CollectionView::position() const
{
    if (m_cancel)
        return m_pending;
    return {m_filter, selectedUrls(), view()->verticalScrollBar()->value(),
            m_inGallery ? m_month->currentData().toInt() : 0};
}

void CollectionView::restorePosition(const ViewPosition &position)
{
    if (m_cancel) {
        m_pending = position;
        return;
    }
    if (m_inGallery) {
        const QSignalBlocker blocker(m_month);
        m_month->setCurrentIndex(qMax(0, m_month->findData(position.month)));
    }
    setFilter(position.filter);
    if (!position.selection.isEmpty()) {
        QSet<QUrl> targets(position.selection.cbegin(), position.selection.cend());
        QItemSelection found;
        const auto add = [&targets, &found](const QModelIndex &index) {
            if (targets.remove(index.data(Qt::UserRole).toUrl()))
                found.select(index, index);
        };
        if (m_inGallery) {
            for (int row = 0; row < m_count && !targets.isEmpty(); ++row)
                add(m_photos->index(row));
        } else {
            for (int i = 0; i < m_home->topLevelItemCount() && !targets.isEmpty(); ++i) {
                auto *group = m_home->topLevelItem(i);
                for (int j = 0; j < group->childCount(); ++j) {
                    auto *item = group->child(j);
                    if (!item->isHidden())
                        add(m_home->indexFromItem(item));
                }
            }
        }
        if (!found.isEmpty()) {
            auto *selection = view()->selectionModel();
            selection->setCurrentIndex(found.first().topLeft(), QItemSelectionModel::NoUpdate);
            selection->select(found, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        }
    }
    if (position.scroll > 0)
        view()->verticalScrollBar()->setValue(position.scroll);
}

QList<QUrl> CollectionView::selectedUrls() const
{
    return selectionUrls(view());
}

bool CollectionView::recentSelected() const
{
    if (m_inGallery)
        return false;
    const auto items = m_home->selectedItems();
    return !items.isEmpty() && std::all_of(items.cbegin(), items.cend(), [](auto *item) {
        return item->data(0, kRecentRole).toBool();
    });
}

int CollectionView::count() const { return m_count; }
void CollectionView::selectAll() { view()->selectAll(); }

void CollectionView::invertSelection()
{
    QAbstractItemView *v = view();
    QAbstractItemModel *model = v->model();
    QItemSelectionModel *selection = v->selectionModel();
    if (!model || !selection)
        return;

    // Every leaf row. On Home the top levels are group headings with the
    // files under them; in the Gallery the list is flat.
    QItemSelection everything;
    const std::function<void(const QModelIndex &, bool)> addLeaves = [&](const QModelIndex &parent, bool topLevel) {
        const int rows = model->rowCount(parent);
        for (int row = 0; row < rows; ++row) {
            const QModelIndex index = model->index(row, 0, parent);
            if (topLevel && model->rowCount(index) > 0) {
                addLeaves(index, false);
            } else if (index.flags().testFlag(Qt::ItemIsSelectable)) {
                everything.select(index, index.siblingAtColumn(model->columnCount() - 1));
            }
        }
    };
    addLeaves(QModelIndex(), true);
    if (!everything.isEmpty())
        selection->select(everything, QItemSelectionModel::Toggle);
}
