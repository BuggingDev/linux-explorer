#include "FileView.h"
#include "FileDrag.h"

#include <QScrollBar>
#include "DirectoryModel.h"
#include "GroupingProxy.h"
#include "Win7Format.h"
#include "aero/text.h"
#include "aero/listview.h"
#include "aero/palette.h"

#include <KConfigGroup>
#include <KFilePreviewGenerator>
#include <KIO/Global>
#include <KIO/PreviewJob>
#include <KSharedConfig>

#include <QAbstractProxyModel>
#include <QApplication>
#include <QBasicTimer>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMouseEvent>
#include <QPersistentModelIndex>
#include <QStyleOption>
#include <QStyleOptionButton>
#include <QTimerEvent>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QRubberBand>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {

constexpr int kMessageTop = 20;

// The selection tick box, when the options have it switched on
constexpr int kCheckSize = 16;
constexpr int kCheckMargin = 2;

// Long enough that dragging across a folder on the way past does not open it
constexpr int kSpringLoadDelay = 700;

// Every thumbnailer KDE turns on by default, videos among them, unless
// explorerrc names its own
//
// Without this the previews fall back to images and folders alone, the rest
// being something Dolphin switches on in its own settings, which Explorer
// does not read. The icon views only, since a slow video thumbnail started
// for the details view could land after switching to icons and leave a 16px
// picture where a large one belongs
QStringList previewPlugins()
{
    const KConfigGroup group(KSharedConfig::openConfig(),
                             QStringLiteral("PreviewSettings"));
    return group.readEntry("Plugins", KIO::PreviewJob::defaultPlugins());
}

// A 48px icon with three lines, and a 32px icon with two
constexpr int kTileWidth = 280;
constexpr int kTileHeight = 60;
constexpr int kContentHeight = 50;

int defaultColumnWidth(int sourceColumn)
{
    switch (sourceColumn) {
    case DirectoryModel::Name:
        return 260;
    case DirectoryModel::ModifiedTime:
    case DirectoryModel::CreationTime:
    case DirectoryModel::AccessTime:
        return 140;
    case DirectoryModel::Type:
        return 130;
    case DirectoryModel::Size:
        return 90;
    default:
        return 110;
    }
}

QString columnTitle(int sourceColumn)
{
    switch (sourceColumn) {
    case DirectoryModel::Name:
        return QObject::tr("Name");
    case DirectoryModel::Size:
        return QObject::tr("Size");
    case DirectoryModel::ModifiedTime:
        return QObject::tr("Date modified");
    case DirectoryModel::CreationTime:
        return QObject::tr("Date created");
    case DirectoryModel::AccessTime:
        return QObject::tr("Date accessed");
    case DirectoryModel::Permissions:
        return QObject::tr("Permissions");
    case DirectoryModel::Owner:
        return QObject::tr("Owner");
    case DirectoryModel::Group:
        return QObject::tr("Group");
    case DirectoryModel::Type:
        return QObject::tr("Type");
    default:
        return {};
    }
}

// Win7's visual order, which is not the order the model stores them in
const QList<int> &visualColumnOrder()
{
    static const QList<int> order = {
        DirectoryModel::Name,
        DirectoryModel::ModifiedTime,
        DirectoryModel::CreationTime,
        DirectoryModel::AccessTime,
        DirectoryModel::Type,
        DirectoryModel::Size,
        DirectoryModel::Permissions,
        DirectoryModel::Owner,
        DirectoryModel::Group,
    };
    return order;
}

// Back to the flat listing the directory model speaks, since with grouping on
// the details view shows a proxy whose indices it cannot read
QModelIndex mapToFlat(const QModelIndex &index, const QAbstractItemModel *flat)
{
    QModelIndex walk = index;
    while (walk.isValid() && walk.model() != flat) {
        const auto *proxy = qobject_cast<const QAbstractProxyModel *>(walk.model());
        if (!proxy)
            return {};
        walk = proxy->mapToSource(walk);
    }
    return walk;
}

// What a tile or content row draws beside an item's icon
struct ItemText {
    QString name;
    QString type;
    // Empty for folders
    QString size;
    QColor primary;
    QColor secondary;
};

// Up to three lines, centred as a block against the icon beside them
void paintTileText(QPainter *painter, const QRect &area, const QFontMetrics &metrics,
                   const ItemText &item)
{
    QStringList lines{item.name};
    if (!item.type.isEmpty())
        lines << item.type;
    if (!item.size.isEmpty())
        lines << item.size;

    const int lineHeight = metrics.height();
    int y = area.top() + (area.height() - lineHeight * lines.size()) / 2;

    for (int i = 0; i < lines.size(); ++i) {
        // Only the name, on the first line, gets the stronger colour
        painter->setPen(i == 0 ? item.primary : item.secondary);

        const QRect lineRect(area.left(), y, area.width(), lineHeight);
        const QString text = metrics.elidedText(lines.at(i), Qt::ElideRight, area.width());
        painter->drawText(lineRect, Qt::AlignLeft | Qt::AlignVCenter, text);
        y += lineHeight;
    }
}

// The name over the type on the left, and the size at the far edge
void paintContentText(QPainter *painter, const QRect &area, const QFontMetrics &metrics,
                      const ItemText &item)
{
    const int lineHeight = metrics.height();
    const int top = area.top() + (area.height() - lineHeight * 2) / 2;

    int sizeWidth = 0;
    if (!item.size.isEmpty())
        sizeWidth = metrics.horizontalAdvance(item.size) + 12;
    const int leftWidth = qMax(20, area.width() - sizeWidth);

    const QRect nameRect(area.left(), top, leftWidth, lineHeight);
    const QRect typeRect(area.left(), top + lineHeight, leftWidth, lineHeight);

    painter->setPen(item.primary);
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                      metrics.elidedText(item.name, Qt::ElideRight, leftWidth));

    painter->setPen(item.secondary);
    painter->drawText(typeRect, Qt::AlignLeft | Qt::AlignVCenter,
                      metrics.elidedText(item.type, Qt::ElideRight, leftWidth));

    if (!item.size.isEmpty()) {
        const QRect sizeRect(area.left() + leftWidth, top, sizeWidth, lineHeight);
        painter->drawText(sizeRect, Qt::AlignRight | Qt::AlignVCenter, item.size);
    }
}

// The two layouts the base delegate has no notion of, plus the inline rename
// editor
//
// The rename is not written back through the model, which would perform it
// without recording it with the undo manager
class ItemDelegate : public QStyledItemDelegate {
public:
    enum Layout { Standard, Tile, Content };

    explicit ItemDelegate(DirectoryModel *model, QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
        , m_model(model)
    {
    }

    void setLayout(Layout layout) { m_layout = layout; }
    void setRowWidth(int width) { m_rowWidth = width; }

    // A row based mode centres the box at the left of the row, where the icon
    // modes get it in the cell's top left corner
    void setCheckBoxes(bool on, bool rowBased)
    {
        m_checkBoxes = on;
        m_rowBased = rowBased;
    }

    bool checkBoxes() const { return m_checkBoxes; }

    // The views need this too, to tell a click on the box from one on the item
    QRect checkRect(const QRect &itemRect) const
    {
        if (!m_checkBoxes)
            return {};
        if (m_rowBased) {
            return QRect(itemRect.left() + kCheckMargin,
                         itemRect.center().y() - kCheckSize / 2,
                         kCheckSize, kCheckSize);
        }
        return QRect(itemRect.left() + kCheckMargin, itemRect.top() + kCheckMargin,
                     kCheckSize, kCheckSize);
    }

    std::function<void(const QModelIndex &, const QString &)> onRename;

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override
    {
        switch (m_layout) {
        case Tile:
            return QSize(kTileWidth, kTileHeight);
        case Content:
            return QSize(qMax(m_rowWidth, 120), kContentHeight);
        case Standard:
        default:
            return QStyledItemDelegate::sizeHint(option, index);
        }
    }

    // Reports the space taken, so the caller can paint clear of it
    int paintCheckBox(QPainter *painter, const QStyleOptionViewItem &option,
                      const QModelIndex &index) const
    {
        // The first logical column is the name whatever the header's order,
        // and a grouping heading has no file to select
        if (!m_checkBoxes || index.column() != 0 || itemFor(index).isNull())
            return 0;

        // The box follows the selection rather than a state of its own
        QStyleOptionButton box;
        box.rect = checkRect(option.rect);
        box.state = QStyle::State_Enabled;
        if (option.state & QStyle::State_Selected)
            box.state |= QStyle::State_On;
        else
            box.state |= QStyle::State_Off;
        QStyle *style = option.widget ? option.widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_IndicatorCheckBox, &box, painter,
                             option.widget);

        return m_rowBased ? kCheckSize + 2 * kCheckMargin : 0;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        if (m_layout == Standard) {
            QStyleOptionViewItem shifted = option;
            // DetailsTree already painted the selection across the row.
            // Repeating the translucent fill per cell darkens the columns
            // and leaves a visible seam where the last column ends.
            if ((option.state & QStyle::State_Selected)
                && qobject_cast<const QTreeView *>(option.widget)) {
                shifted.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver);
                shifted.palette.setBrush(QPalette::Text, option.palette.highlightedText());
            }
            // The icon modes need no shift, the box sitting over empty space
            const int reserved = paintCheckBox(painter, option, index);
            shifted.rect.setLeft(shifted.rect.left() + reserved);
            QStyledItemDelegate::paint(painter, shifted, index);
            return;
        }

        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        // initStyleOption has already fetched both roles from the proxy.
        const QIcon icon = opt.icon;
        const QString name = opt.text;
        // The style still draws the row, so only the content is ours, hence
        // stripping the icon and text out first
        opt.text.clear();
        opt.icon = QIcon();
        opt.features &= ~QStyleOptionViewItem::HasDecoration;
        QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        // After the background, or the row's highlight would paint over it
        const int reserved = paintCheckBox(painter, option, index);

        const bool selected = opt.state & QStyle::State_Selected;
        const int iconSize = (m_layout == Tile) ? 48 : 32;
        const QRect body = option.rect.adjusted(4 + reserved, 3, -6, -3);

        const QRect iconRect(body.left(),
                             body.top() + (body.height() - iconSize) / 2,
                             iconSize, iconSize);
        const QIcon::Mode iconMode = selected ? QIcon::Selected : QIcon::Normal;
        icon.paint(painter, iconRect, Qt::AlignCenter, iconMode);

        const QRect textArea = body.adjusted(iconSize + 8, 0, 0, 0);
        const ItemText text = itemText(index, name, selected, opt.palette);

        painter->save();
        painter->setFont(opt.font);
        const QFontMetrics metrics(opt.font);
        if (m_layout == Tile)
            paintTileText(painter, textArea, metrics, text);
        else
            paintContentText(painter, textArea, metrics, text);
        painter->restore();
    }

    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        auto *line = qobject_cast<QLineEdit *>(editor);
        if (!line) {
            QStyledItemDelegate::setEditorData(editor, index);
            return;
        }

        // The real name on disk, since committing a friendly label or an
        // elided extension would rename the file to a caption
        const KFileItem item = itemFor(index);
        QString name;
        if (item.isNull())
            name = index.data(Qt::DisplayRole).toString();
        else
            name = item.name();
        line->setText(name);

        // Windows preselects the base name, leaving the extension alone
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        const bool hasExtension = dot > 0 && !item.isNull() && !item.isDir();
        line->setProperty("renameFile", !item.isNull() && !item.isDir());
        const int baseNameLength = hasExtension ? dot : name.length();
        line->setSelection(0, baseNameLength);
    }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        auto *line = qobject_cast<QLineEdit *>(object);
        if (line && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_F2 && !key->modifiers()) {
                event->accept();
                if (event->type() == QEvent::ShortcutOverride)
                    return true;
                const int dot = line->text().lastIndexOf(QLatin1Char('.'));
                if (!line->property("renameFile").toBool() || dot <= 0 || dot + 1 == line->text().size())
                    line->selectAll();
                else if (line->selectionStart() == 0 && line->selectionLength() == dot)
                    line->setSelection(dot + 1, line->text().size() - dot - 1);
                else if (line->selectionStart() == dot + 1)
                    line->selectAll();
                else
                    line->setSelection(0, dot);
                return true;
            }
        }
        return QStyledItemDelegate::eventFilter(object, event);
    }

    void setModelData(QWidget *editor, QAbstractItemModel *,
                      const QModelIndex &index) const override
    {
        auto *line = qobject_cast<QLineEdit *>(editor);
        if (!line || !onRename)
            return;
        onRename(index, line->text().trimmed());
    }

private:
    // The index belongs to whichever model the view is currently on
    KFileItem itemFor(const QModelIndex &index) const
    {
        return m_model->itemForIndex(mapToFlat(index, m_model->model()));
    }

    ItemText itemText(const QModelIndex &index, const QString &name, bool selected,
                      const QPalette &palette) const
    {
        const KFileItem item = itemFor(index);

        ItemText text;
        text.name = name;
        if (!item.isNull())
            text.type = item.isDir() ? tr("File folder") : item.mimeComment();
        if (!item.isNull() && !item.isDir())
            text.size = Win7Format::byteSize(item.size());

        if (selected) {
            text.primary = palette.color(QPalette::HighlightedText);
            text.secondary = palette.color(QPalette::HighlightedText);
        } else {
            text.primary = Aero::Palette::rgb(Aero::Palette::Text);
            text.secondary = Aero::Palette::rgb(Aero::Palette::MutedText);
        }
        return text;
    }

    DirectoryModel *m_model = nullptr;
    Layout m_layout = Standard;
    int m_rowWidth = 400;
    bool m_checkBoxes = false;
    bool m_rowBased = true;
};

// Shared drag and drop plumbing
//
// The drop is overridden because Qt would otherwise hand it to the model, which
// refuses, where it has to become a KIO job, and the drag is overridden because
// the base class accepts drops only over rows advertising themselves as targets
// and leaves the empty space rejecting everything
template <typename Base>
class DropTarget : public FileDrag::Source<Base> {
public:
    using FileDrag::Source<Base>::Source;

    std::function<void(QDropEvent *)> onDrop;

    // Spring loaded folders, where resting on one during a drag opens it
    std::function<void(const QModelIndex &)> onHoverOpen;

protected:
    void startDrag(Qt::DropActions actions) override
    {
        Q_UNUSED(actions)   // the full set is offered below instead
        // Ask the model for its normal KIO payload, once per selected file.
        // Avoid Qt's snapshot of the bounding box of all selected cells.
        QModelIndexList rows;
        for (const auto &range : this->selectionModel()->selection()) {
            if (!range.isValid() || range.left() != 0)
                continue;
            for (int row = range.top(); row <= range.bottom(); ++row) {
                const auto index = this->model()->index(row, 0, range.parent());
                if (index.flags().testFlag(Qt::ItemIsDragEnabled))
                    rows.append(index);
            }
        }
        if (!rows.isEmpty()) {
            if (auto *data = this->model()->mimeData(rows))
                // All three actions offered explicitly: Qt picks among
                // them from the modifiers held during the drag, Ctrl for
                // copy, Shift for move and Alt for a link, over the
                // view's own default.
                this->dragItems(data, rows.size(),
                                Qt::CopyAction | Qt::MoveAction | Qt::LinkAction,
                                this->defaultDropAction());
        }
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        Base::dragEnterEvent(event);
        if (!event->isAccepted() && event->mimeData()->hasUrls())
            event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        // The base call runs first so the drop indicator is still drawn, and
        // only the verdict is overridden
        Base::dragMoveEvent(event);
        if (!event->isAccepted() && event->mimeData()->hasUrls())
            event->acceptProposedAction();

        // Restarted on every row change, so only resting on one opens it
        const QModelIndex under = this->indexAt(event->position().toPoint());
        if (event->source() == this && this->selectionModel()->isSelected(under.siblingAtColumn(0))) {
            cancelHover();
            return;
        }
        if (under == m_hoverIndex)
            return;
        m_hoverIndex = under;
        if (under.isValid())
            m_hoverTimer.start(kSpringLoadDelay, this);
        else
            m_hoverTimer.stop();
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override
    {
        cancelHover();
        Base::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent *event) override
    {
        cancelHover();
        if (onDrop)
            onDrop(event);
        else
            Base::dropEvent(event);
    }

    void timerEvent(QTimerEvent *event) override
    {
        if (event->timerId() != m_hoverTimer.timerId()) {
            // The views run timers of their own
            Base::timerEvent(event);
            return;
        }

        m_hoverTimer.stop();
        const QModelIndex target = m_hoverIndex;
        m_hoverIndex = QModelIndex();
        if (onHoverOpen && target.isValid())
            onHoverOpen(target);
    }

private:
    void cancelHover()
    {
        m_hoverTimer.stop();
        m_hoverIndex = QModelIndex();
    }

    QBasicTimer m_hoverTimer;
    QPersistentModelIndex m_hoverIndex;
};

// The details view, plus the rubber band a tree lacks, which starts only on a
// press that missed every row so it cannot compete with dragging an item out.
// The band and the selected row's highlight are the style's own, as the icon
// views' are, so every view's selection looks the same
class DetailsTree : public DropTarget<QTreeView> {
public:
    using DropTarget<QTreeView>::DropTarget;

    void keyPressEvent(QKeyEvent *event) override
    {
        // Fit all columns to their contents: Ctrl+numpad-Plus, or Ctrl+*
        // where there is no keypad. The main keyboard's Ctrl+Plus zooms
        // instead, as it does everywhere else in the window.
        const auto mods = event->modifiers() & ~Qt::KeypadModifier;
        const bool numpadPlus = event->key() == Qt::Key_Plus
            && event->modifiers().testFlag(Qt::KeypadModifier);
        if ((mods == Qt::ControlModifier || mods == (Qt::ControlModifier | Qt::ShiftModifier))
            && (numpadPlus || event->key() == Qt::Key_Asterisk)) {
            for (int column = 0; column < header()->count(); ++column) {
                if (!isColumnHidden(column))
                    resizeColumnToContents(column);
            }
            event->accept();
            return;
        }
        DropTarget<QTreeView>::keyPressEvent(event);
    }

    QModelIndex indexAt(const QPoint &point) const override
    {
        const auto hit = QTreeView::indexAt(point);
        if (hit.isValid() || !viewport()->rect().contains(point)
            || point.x() < header()->length() - header()->offset() || !selectionModel())
            return hit;
        // The selection extends beyond the last column. Its painted tail must
        // drag the same row, while empty space still starts a selection band.
        const auto row = QTreeView::indexAt(QPoint(0, point.y())).siblingAtColumn(0);
        return selectionModel()->isSelected(row) ? row : QModelIndex();
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && !indexAt(event->pos()).isValid()) {
            m_banding = true;
            m_origin = event->pos();
            // A modifier adds to the selection, so the starting point is
            // remembered and reapplied on every move
            if (!(event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)))
                clearSelection();
            m_initial = selectionModel()->selection();
            // Held for the drag, since a selection moving under the pointer can
            // cost the view the release
            viewport()->grabMouse();
            return;
        }
        DropTarget<QTreeView>::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_banding) {
            DropTarget<QTreeView>::mouseMoveEvent(event);
            return;
        }
        // A release that never arrived, with no button held any more
        if (!(event->buttons() & Qt::LeftButton)) {
            endBand();
            return;
        }

        const QRect rect = QRect(m_origin, event->pos()).normalized();
        if (rect != m_bandRect) {
            m_bandRect = rect;
            viewport()->update();
        }

        selectionModel()->select(m_initial, QItemSelectionModel::ClearAndSelect);

        // Qt finds the rows from the band's corners, and a corner out in the
        // empty space past the last column or the last row finds no row,
        // which it takes as running to the end and selects every row below
        // the start, so the band is cut down to where the rows are first
        const QRect covered = rect.intersected(rowsArea());
        if (!covered.isEmpty())
            setSelection(covered, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_banding) {
            endBand();
            return;
        }
        DropTarget<QTreeView>::mouseReleaseEvent(event);
    }

    // The band is the style's own, as the icon views' is, painted here so that
    // no stylesheet can restyle it into a bare outline
    void paintEvent(QPaintEvent *event) override
    {
        QTreeView::paintEvent(event);
        if (m_bandRect.isNull())
            return;

        QPainter painter(viewport());
        QStyleOptionRubberBand option;
        option.initFrom(this);
        option.shape = QRubberBand::Rectangle;
        option.opaque = false;
        option.rect = m_bandRect;
        style()->drawControl(QStyle::CE_RubberBand, &option, &painter, this);
    }

    // The selected row is one box, edge to edge: the style's item selection is
    // laid across the whole row before the cells, which then sit over it, so no
    // seams show between the cells
    void drawRow(QPainter *painter, const QStyleOptionViewItem &options,
                 const QModelIndex &index) const override
    {
        if (selectionModel()->isSelected(index)) {
            QStyleOptionViewItem row = options;
            row.rect = QRect(QPoint(0, options.rect.top()),
                             QPoint(viewport()->width() - 1, options.rect.bottom()));
            row.state |= QStyle::State_Selected;
            row.viewItemPosition = QStyleOptionViewItem::Middle;
            style()->drawPrimitive(QStyle::PE_PanelItemViewItem, &row, painter, this);
        }
        QTreeView::drawRow(painter, options, index);
    }

    void endBand()
    {
        m_banding = false;
        m_bandRect = QRect();
        viewport()->releaseMouse();
        viewport()->update();
    }

private:
    // From the first row's top to the last visible row's bottom, and across
    // the columns, in viewport coordinates
    QRect rowsArea() const
    {
        const int rows = model() ? model()->rowCount() : 0;
        if (rows == 0)
            return {};

        // The last row on screen, inside the last group when grouped
        QModelIndex last = model()->index(rows - 1, 0);
        while (isExpanded(last) && model()->rowCount(last) > 0) {
            const int children = model()->rowCount(last);
            last = model()->index(children - 1, 0, last);
        }

        const int top = visualRect(model()->index(0, 0)).top();
        const int bottom = visualRect(last).bottom();
        const int left = -header()->offset();
        const int right = left + header()->length() - 1;
        return QRect(QPoint(left, top), QPoint(right, bottom));
    }

    // In viewport coordinates, painted over the rows
    QRect m_bandRect;
    QItemSelection m_initial;
    QPoint m_origin;
    bool m_banding = false;
};

using IconList = DropTarget<QListView>;

} // namespace

void FileView::onRenameDelegate(const QModelIndex &index, const QString &name)
{
    const KFileItem item = itemAtViewIndex(index);
    const bool nameChanged = !item.isNull() && !name.isEmpty() && name != item.name();

    if (nameChanged) {
        Q_EMIT renameRequested(item.url(), name);
        return;
    }

    selectUrl(item.url());
}

QUrl FileView::dropDestinationAt(QAbstractItemView *view, const QPoint &pos) const
{
    // A folder under the cursor takes the drop, and anywhere else it goes into
    // the folder on show
    const KFileItem item = itemAtViewIndex(view->indexAt(pos));
    if (!item.isNull() && item.isDir())
        return item.url();
    return m_destination;
}

FileView::FileView(DirectoryModel *model, QWidget *parent)
    : QWidget(parent)
    , m_model(model)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_stack = new QStackedWidget;
    root->addWidget(m_stack);

    buildDetailsView();
    buildIconView();

    m_grouping = new GroupingProxy(m_model, this);
    // Any rebuild collapses the tree, so the groups are reopened every time,
    // and queued since a direct connection would run before the view's own
    // reset handling and be undone by it
    connect(m_grouping, &QAbstractItemModel::modelReset, this, [this] {
        if (grouped())
            m_details->expandAll();
    }, Qt::QueuedConnection);

    // One selection model for both views, so switching modes keeps it
    rebindSelection();

    // Parented here rather than to a viewport, so it survives the views being
    // swapped under it
    m_message = new QLabel(this);
    m_message->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_message->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    // The muted blue-grey Win7 sets its empty-folder line in, not body text
    m_message->setStyleSheet(QStringLiteral("background: transparent; color: %1;")
                             .arg(QLatin1String(Aero::Palette::MutedText)));
    Aero::setPointSize(m_message, 9);
    m_message->hide();

    // Tick box clicks are caught before they turn into selections
    m_details->viewport()->installEventFilter(this);
    m_icons->viewport()->installEventFilter(this);

    m_checkBoxes = Settings::useCheckBoxes();
    applyMode();
}

void FileView::buildDetailsView()
{
    auto *tree = new DetailsTree;
    m_details = tree;
    m_details->setModel(m_model->model());
    m_details->setContextMenuPolicy(Qt::CustomContextMenu);
    m_details->setDragDropMode(QAbstractItemView::DragDrop);
    m_details->setDefaultDropAction(Qt::MoveAction);
    m_details->setDropIndicatorShown(true);
    m_details->setAutoScroll(true);   // edge scrolling during drags, stated
    Aero::setPointSize(m_details, 9);
    Aero::configureListTree(m_details);

    tree->onDrop = [this](QDropEvent *event) {
        const QUrl destination = dropDestinationAt(m_details, event->position().toPoint());
        Q_EMIT dropped(event, destination);
    };

    // Only folders spring open, a drag resting on a file heading for the
    // folder behind it
    tree->onHoverOpen = [this](const QModelIndex &index) {
        const KFileItem item = itemAtViewIndex(index);
        if (!item.isNull() && item.isDir())
            Q_EMIT springLoaded(item.url());
    };

    auto *delegate = new ItemDelegate(m_model, this);
    delegate->onRename = [this](const QModelIndex &index, const QString &name) {
        onRenameDelegate(index, name);
    };
    m_details->setItemDelegate(delegate);

    QHeaderView *header = m_details->header();
    header->setSectionsMovable(true);
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header, &QHeaderView::customContextMenuRequested,
            this, &FileView::showHeaderMenu);

    // Not the view's own activation, which follows the style's single click
    // hint, where the folder options have to override it
    bindActivation(m_details);
    connect(m_details, &QTreeView::customContextMenuRequested, this,
            [this](const QPoint &pos) {
        const bool onItem = m_details->indexAt(pos).isValid();
        // A click that missed every row gets the folder's menu, so the
        // selection is dropped or the properties report on it instead
        if (!onItem)
            m_details->clearSelection();
        Q_EMIT contextMenuRequested(m_details->viewport()->mapToGlobal(pos),
                                    onItem);
    });

    // On for the visible view only, both generators running against the same
    // model, so leaving the hidden one on renders every file twice
    m_detailsPreviews = new KFilePreviewGenerator(m_details);
    m_detailsPreviews->setPreviewShown(false);

    m_stack->addWidget(m_details);
    configureColumns();
}

void FileView::buildIconView()
{
    auto *list = new IconList;
    m_icons = list;
    m_icons->setModel(m_model->model());
    m_icons->setModelColumn(0);
    m_icons->setContextMenuPolicy(Qt::CustomContextMenu);
    m_icons->setDragDropMode(QAbstractItemView::DragDrop);
    m_icons->setDefaultDropAction(Qt::MoveAction);
    m_icons->setDropIndicatorShown(true);
    m_icons->setAutoScroll(true);   // edge scrolling during drags, stated
    m_icons->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_icons->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_icons->setFrameShape(QFrame::NoFrame);
    m_icons->setResizeMode(QListView::Adjust);
    m_icons->setSelectionRectVisible(true);
    m_icons->setMovement(QListView::Static);
    Aero::setPointSize(m_icons, 9);

    list->onDrop = [this](QDropEvent *event) {
        const QUrl destination = dropDestinationAt(m_icons, event->position().toPoint());
        Q_EMIT dropped(event, destination);
    };

    // Only folders spring open, a drag resting on a file heading for the
    // folder behind it
    list->onHoverOpen = [this](const QModelIndex &index) {
        const KFileItem item = itemAtViewIndex(index);
        if (!item.isNull() && item.isDir())
            Q_EMIT springLoaded(item.url());
    };

    auto *delegate = new ItemDelegate(m_model, this);
    delegate->onRename = [this](const QModelIndex &index, const QString &name) {
        onRenameDelegate(index, name);
    };
    m_icons->setItemDelegate(delegate);

    // The icon views never show the grouping proxy, but map anyway so both
    // paths keep the promise by construction
    bindActivation(m_icons);
    connect(m_icons, &QListView::customContextMenuRequested, this,
            [this](const QPoint &pos) {
        const bool onItem = m_icons->indexAt(pos).isValid();
        if (!onItem)
            m_icons->clearSelection();
        Q_EMIT contextMenuRequested(m_icons->viewport()->mapToGlobal(pos),
                                    onItem);
    });

    m_iconPreviews = new KFilePreviewGenerator(m_icons);
    m_iconPreviews->setEnabledPlugins(previewPlugins());
    m_iconPreviews->setPreviewShown(false);

    m_stack->addWidget(m_icons);
}

void FileView::configureColumns()
{
    QHeaderView *header = m_details->header();

    // Win7 gives every column a fixed width and leaves the remainder empty,
    // where the shared setup stretches the last section and would strand its
    // values at the window edge
    header->setStretchLastSection(false);

    int visual = 0;
    for (int source : visualColumnOrder()) {
        const int logical = m_model->viewColumnFor(source);
        if (logical < 0)
            continue;
        header->moveSection(header->visualIndex(logical), visual++);

        // Once only, applying it again undoing the user's dragged widths
        if (!m_sizedColumns.contains(source)) {
            m_details->setColumnWidth(logical, defaultColumnWidth(source));
            m_sizedColumns.insert(source);
        }
    }
}

void FileView::showHeaderMenu(const QPoint &pos)
{
    QMenu menu(this);

    // Name is absent, every other column annotating it
    for (int source : visualColumnOrder()) {
        if (source == DirectoryModel::Name)
            continue;

        QAction *action = menu.addAction(columnTitle(source));
        action->setCheckable(true);
        action->setChecked(m_model->isColumnVisible(source));
        connect(action, &QAction::toggled, this, [this, source](bool on) {
            // Adding or removing a column renumbers everything after it, so
            // the sort is restated in source terms and applied again
            int sortColumn = m_model->sortColumn();
            if (sortColumn < 0)
                sortColumn = DirectoryModel::Name;
            const Qt::SortOrder order = m_model->sortOrder();

            m_model->setColumnVisible(source, on);

            int indicatorColumn = m_model->viewColumnFor(sortColumn);
            if (indicatorColumn < 0)
                indicatorColumn = 0;
            m_details->header()->setSortIndicator(indicatorColumn, order);
            m_model->sort(sortColumn, order);
            configureColumns();
        });
    }

    menu.addSeparator();
    menu.addAction(tr("Size All Columns to Fit"), this, [this] {
        for (int column = 0; column < m_model->visibleColumns().size(); ++column)
            m_details->resizeColumnToContents(column);
    });

    menu.exec(m_details->header()->mapToGlobal(pos));
}

bool FileView::grouped() const
{
    return m_details->model() == m_grouping;
}

KFileItem FileView::itemAtViewIndex(const QModelIndex &index) const
{
    return m_model->itemForIndex(mapToFlat(index, m_model->model()));
}

void FileView::rebindSelection()
{
    // Not while grouping is on, the views then being on different models and a
    // selection model belonging to one
    if (!grouped())
        m_icons->setSelectionModel(m_details->selectionModel());

    const QList<QAbstractItemView *> views = {m_details, m_icons};
    for (QAbstractItemView *view : views) {
        if (QItemSelectionModel *selection = view->selectionModel()) {
            // Setting a model hands the view a fresh selection model but
            // leaves the old one's connections in place
            disconnect(selection, &QItemSelectionModel::selectionChanged,
                       this, &FileView::selectionChanged);
            connect(selection, &QItemSelectionModel::selectionChanged,
                    this, &FileView::selectionChanged);
        }
    }
}

void FileView::setGroupColumn(int sourceColumn)
{
    if (m_grouping->groupColumn() == sourceColumn)
        return;

    const bool enabling = sourceColumn >= 0;
    const bool wasGrouped = grouped();

    // Setting a model resets the header, and the widths should survive that
    const QByteArray header = m_details->header()->saveState();

    m_grouping->setGroupColumn(sourceColumn);

    if (enabling && !wasGrouped) {
        m_grouping->setSourceModel(m_model->model());
        m_details->setModel(m_grouping);
        m_details->setRootIsDecorated(true);
        m_details->setItemsExpandable(true);
        m_details->header()->restoreState(header);
        rebindSelection();
    } else if (!enabling && wasGrouped) {
        m_details->setModel(m_model->model());
        m_details->setRootIsDecorated(false);
        m_details->setItemsExpandable(false);
        m_details->header()->restoreState(header);
        rebindSelection();
    }

    if (enabling) {
        m_details->expandAll();
        // Only the details view can draw groups
        setViewMode(Settings::ViewMode::Details);
    }

    Q_EMIT groupColumnChanged(m_grouping->groupColumn());
    Q_EMIT selectionChanged();
}

int FileView::groupColumn() const
{
    return m_grouping->groupColumn();
}

void FileView::setViewMode(Settings::ViewMode mode)
{
    if (m_mode == mode)
        return;

    // The icon views show one level, so picking one drops the grouping rather
    // than hiding every file inside its heading
    if (mode != Settings::ViewMode::Details && groupColumn() >= 0)
        setGroupColumn(-1);

    m_mode = mode;
    applyMode();
    Q_EMIT viewModeChanged(mode);
}

void FileView::applyMode()
{
    const int iconSize = Settings::iconSizeFor(m_mode);
    const bool details = (m_mode == Settings::ViewMode::Details);

    // The size goes in before previews are switched on, since KDE quietly
    // ignores switching them on for a view with no icon size yet, which left
    // a window opening straight into an icon view without thumbnails until
    // something resized it
    if (details)
        m_details->setIconSize(QSize(iconSize, iconSize));
    else
        m_icons->setIconSize(QSize(iconSize, iconSize));

    // Only the view on show generates previews
    m_detailsPreviews->setPreviewShown(details);
    m_iconPreviews->setPreviewShown(!details);

    if (details) {
        auto *delegate = static_cast<ItemDelegate *>(m_details->itemDelegate());
        delegate->setCheckBoxes(m_checkBoxes, true);
        m_stack->setCurrentWidget(m_details);
        repositionMessage();
        return;
    }

    m_stack->setCurrentWidget(m_icons);

    auto *delegate = static_cast<ItemDelegate *>(m_icons->itemDelegate());

    // Full width rows put the box at the left, the grid modes in the corner
    const bool rowBased = m_mode == Settings::ViewMode::List
                       || m_mode == Settings::ViewMode::Content;
    delegate->setCheckBoxes(m_checkBoxes, rowBased);

    switch (m_mode) {
    case Settings::ViewMode::List:
        delegate->setLayout(ItemDelegate::Standard);
        m_icons->setViewMode(QListView::ListMode);
        m_icons->setFlow(QListView::TopToBottom);
        m_icons->setWrapping(true);
        m_icons->setWordWrap(false);
        m_icons->setUniformItemSizes(false);
        m_icons->setGridSize(QSize());
        m_icons->setTextElideMode(Qt::ElideRight);
        break;

    case Settings::ViewMode::Tiles:
        delegate->setLayout(ItemDelegate::Tile);
        m_icons->setViewMode(QListView::IconMode);
        m_icons->setFlow(QListView::LeftToRight);
        m_icons->setWrapping(true);
        m_icons->setWordWrap(false);
        m_icons->setUniformItemSizes(true);
        m_icons->setGridSize(QSize(kTileWidth, kTileHeight));
        break;

    case Settings::ViewMode::Content:
        // The grid width spans the viewport, so it is restated on every resize
        delegate->setLayout(ItemDelegate::Content);
        m_icons->setViewMode(QListView::ListMode);
        m_icons->setFlow(QListView::TopToBottom);
        m_icons->setWrapping(false);
        m_icons->setWordWrap(false);
        m_icons->setUniformItemSizes(true);
        delegate->setRowWidth(m_icons->viewport()->width());
        m_icons->setGridSize(QSize(m_icons->viewport()->width(), kContentHeight));
        break;

    default:
        // Room for two lines of wrapped name beneath the icon
        delegate->setLayout(ItemDelegate::Standard);
        m_icons->setViewMode(QListView::IconMode);
        m_icons->setFlow(QListView::LeftToRight);
        m_icons->setWrapping(true);
        m_icons->setWordWrap(true);
        m_icons->setUniformItemSizes(true);
        m_icons->setTextElideMode(Qt::ElideRight);
        m_icons->setGridSize(QSize(qMax(iconSize + 24, 80),
                                   iconSize + 4 * fontMetrics().height()));
        break;
    }

    // QListView treats a Static movement as "nothing may be dragged", so both
    // setMovement() and setViewMode() switch dragging off along with the
    // viewport's drops, undoing the DragDrop mode set when the view was built
    m_icons->setDragEnabled(true);
    m_icons->viewport()->setAcceptDrops(true);

    repositionMessage();
}

QAbstractItemView *FileView::currentView() const
{
    if (m_mode == Settings::ViewMode::Details)
        return m_details;
    return m_icons;
}

void FileView::focusView()
{
    currentView()->setFocus(Qt::TabFocusReason);
}

void FileView::bindActivation(QAbstractItemView *view)
{
    // Activation promises an index into the flat listing, so map first
    const auto activate = [this](const QModelIndex &index) {
        const QModelIndex flat = mapToFlat(index, m_model->model());
        if (flat.isValid())
            Q_EMIT activated(flat);
    };

    connect(view, &QAbstractItemView::clicked, this,
            [this, activate](const QModelIndex &index) {
        if (m_singleClick && QApplication::keyboardModifiers() == Qt::NoModifier)
            activate(index);
    });
    connect(view, &QAbstractItemView::doubleClicked, this,
            [this, activate](const QModelIndex &index) {
        if (!m_singleClick)
            activate(index);
    });

    // A shortcut scoped to the view rather than a key handler, so neither view
    // class has to know about it
    for (const QKeySequence &key : {QKeySequence(Qt::Key_Return),
                                    QKeySequence(Qt::Key_Enter)}) {
        auto *action = new QAction(view);
        action->setShortcut(key);
        action->setShortcutContext(Qt::WidgetShortcut);
        connect(action, &QAction::triggered, this, [view, activate] {
            const QModelIndex current = view->currentIndex();
            if (current.isValid())
                activate(current);
        });
        view->addAction(action);
    }
}

void FileView::setSingleClickToOpen(bool single)
{
    m_singleClick = single;
    // The pointing hand is what says a single click will do something
    const Qt::CursorShape shape = single ? Qt::PointingHandCursor : Qt::ArrowCursor;
    m_details->viewport()->setCursor(shape);
    m_icons->viewport()->setCursor(shape);
}

void FileView::setCheckBoxesVisible(bool visible)
{
    m_checkBoxes = visible;
    applyMode();   // the delegates are configured from there, per mode
    m_details->viewport()->update();
    m_icons->viewport()->update();
}

int FileView::scrollPosition() const
{
    return currentView()->verticalScrollBar()->value();
}

void FileView::setScrollPosition(int position)
{
    currentView()->verticalScrollBar()->setValue(position);
}

bool FileView::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::MouseButtonPress)
        return QWidget::eventFilter(watched, event);

    QAbstractItemView *view = currentView();
    if (watched != view->viewport())
        return QWidget::eventFilter(watched, event);

    auto *mouse = static_cast<QMouseEvent *>(event);

    if (mouse->button() == Qt::MiddleButton) {
        const QModelIndex flat =
            mapToFlat(view->indexAt(mouse->position().toPoint()), m_model->model());
        if (flat.isValid())
            Q_EMIT middleClicked(flat, mouse->modifiers());
        return true;
    }

    if (!m_checkBoxes || mouse->button() != Qt::LeftButton)
        return QWidget::eventFilter(watched, event);

    const QPoint pos = mouse->position().toPoint();
    const QModelIndex index = view->indexAt(pos);
    // Group headings have no box, so their clicks are ordinary ones
    if (!index.isValid() || itemAtViewIndex(index).isNull())
        return QWidget::eventFilter(watched, event);

    // Both views are given this delegate at construction and never any other,
    // and it carries no meta object for a checked cast to work from
    auto *delegate = static_cast<ItemDelegate *>(view->itemDelegate());
    if (!delegate->checkRect(view->visualRect(index)).contains(pos))
        return QWidget::eventFilter(watched, event);

    // A tick toggles that row alone, which is what the box is for
    QItemSelectionModel::SelectionFlags flags = QItemSelectionModel::Rows;
    if (view->selectionModel()->isSelected(index))
        flags |= QItemSelectionModel::Deselect;
    else
        flags |= QItemSelectionModel::Select;
    view->selectionModel()->select(index, flags);
    return true;
}

QItemSelectionModel *FileView::selectionModel() const
{
    return m_details->selectionModel();
}

QModelIndexList FileView::selectedIndexes() const
{
    QAbstractItemView *view = currentView();
    QItemSelectionModel *selection = view->selectionModel();
    if (!selection)
        return {};

    // Both views share a selection, which may cover all columns or just
    // the name. Only materialise the name index, once per selected file.
    const bool mapGroups = view == m_details && grouped();
    const QItemSelection ranges = selection->selection();
    QModelIndexList mapped;
    for (const QItemSelectionRange &range : ranges) {
        if (!range.isValid() || range.left() != 0)
            continue;
        const QModelIndex parent = range.parent();
        if (mapGroups && !parent.isValid())
            continue; // group headings
        for (int row = range.top(); row <= range.bottom(); ++row) {
            const QModelIndex index = view->model()->index(row, 0, parent);
            const QModelIndex source = mapGroups ? m_grouping->mapToSource(index) : index;
            if (!source.isValid())
                continue;
            const auto flags = source.flags();
            if ((flags & Qt::ItemIsSelectable) && (flags & Qt::ItemIsEnabled))
                mapped.append(source);
        }
    }
    return mapped;
}

QModelIndex FileView::viewIndexFor(const QUrl &url) const
{
    const QModelIndex flat = m_model->indexForUrl(url);
    if (!flat.isValid())
        return {};
    if (currentView() == m_details && grouped()) {
        m_grouping->ensureCurrent();
        return m_grouping->mapFromSource(flat);
    }
    return flat;
}

void FileView::renameItem(const QUrl &url)
{
    const QModelIndex index = viewIndexFor(url);
    if (!index.isValid())
        return;

    QAbstractItemView *view = currentView();
    // Editing is off by default, so a stray double click cannot start a rename
    view->setEditTriggers(QAbstractItemView::AllEditTriggers);
    view->setCurrentIndex(index);
    view->edit(index);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
}

bool FileView::selectUrl(const QUrl &url, bool startRename)
{
    const QModelIndex index = viewIndexFor(url);
    if (!index.isValid())
        return false;

    QAbstractItemView *view = currentView();
    view->setCurrentIndex(index);
    view->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect
                                              | QItemSelectionModel::Rows);
    view->scrollTo(index, QAbstractItemView::EnsureVisible);
    if (startRename)
        renameItem(url);
    return true;
}

QList<QUrl> FileView::selectUrls(const QList<QUrl> &urls)
{
    QAbstractItemView *view = currentView();
    QItemSelectionModel *selection = view->selectionModel();
    if (!selection)
        return urls;

    QList<QUrl> missing;
    QModelIndexList found;
    found.reserve(urls.size());
    for (const QUrl &url : urls) {
        const QModelIndex index = viewIndexFor(url);
        if (index.isValid())
            found.append(index);
        else
            missing.append(url);
    }

    // The existing selection is left alone, so a request naming a file that
    // never turns up changes nothing rather than clearing it
    if (found.isEmpty())
        return missing;

    // Keep focus on the first requested file, even if the view sorts it last.
    // Adjacent rows under the same heading form one range. A single selection
    // change also means just one preview and details pane update.
    const QModelIndex current = found.constFirst();
    const bool byGroup = grouped();
    std::sort(found.begin(), found.end(), [byGroup](const QModelIndex &a, const QModelIndex &b) {
        if (byGroup && a.internalId() != b.internalId())
            return a.internalId() < b.internalId();
        return a.row() < b.row();
    });
    QItemSelection ranges;
    const int lastColumn = view->model()->columnCount() - 1;
    for (int first = 0; first < found.size();) {
        int last = first;
        while (last + 1 < found.size()
               && (!byGroup || found.at(last + 1).internalId() == found.at(first).internalId())
               && found.at(last + 1).row() <= found.at(last).row() + 1)
            ++last;
        ranges.select(found.at(first), found.at(last).siblingAtColumn(lastColumn));
        first = last + 1;
    }
    selection->setCurrentIndex(current, QItemSelectionModel::NoUpdate);
    selection->select(ranges, QItemSelectionModel::ClearAndSelect);
    view->scrollTo(current, QAbstractItemView::EnsureVisible);
    return missing;
}

void FileView::sortBy(int sourceColumn, Qt::SortOrder order)
{
    int logical = m_model->viewColumnFor(sourceColumn);
    if (logical < 0) {
        // Sorting by a column that is not on show brings it on, since the
        // Sort menu offering it and then doing nothing would be worse
        m_model->setColumnVisible(sourceColumn, true);
        configureColumns();
        logical = m_model->viewColumnFor(sourceColumn);
        if (logical < 0)
            return;
    }
    m_details->header()->setSortIndicator(logical, order);
}

void FileView::selectAll()
{
    currentView()->selectAll();
}

void FileView::invertSelection()
{
    QAbstractItemView *view = currentView();
    QAbstractItemModel *model = view->model();
    QItemSelectionModel *selection = view->selectionModel();
    if (!model || !selection)
        return;

    const int columns = model->columnCount();
    const int rows = model->rowCount();
    if (rows == 0 || columns == 0)
        return;

    // In one call, since each one reports a change and doing it per row would
    // rebuild the details pane once per file
    QItemSelection everything;
    if (view == m_details && grouped()) {
        // The files live under the headings, so each group is its own range
        for (int group = 0; group < rows; ++group) {
            const QModelIndex heading = model->index(group, 0);
            const int files = model->rowCount(heading);
            if (files == 0)
                continue;
            const QModelIndex first = model->index(0, 0, heading);
            const QModelIndex last = model->index(files - 1, columns - 1, heading);
            everything.select(first, last);
        }
    } else {
        const QModelIndex first = model->index(0, 0);
        const QModelIndex last = model->index(rows - 1, columns - 1);
        everything.select(first, last);
    }

    selection->select(everything, QItemSelectionModel::Toggle);
}

QByteArray FileView::headerState() const
{
    return m_details->header()->saveState();
}

void FileView::setHeaderState(const QByteArray &state)
{
    if (state.isEmpty())
        return;
    m_details->header()->restoreState(state);
    // Or the restored widths go the next time a column is switched on
    for (int source : visualColumnOrder())
        m_sizedColumns.insert(source);
}

void FileView::setStatusMessage(const QString &message)
{
    m_message->setText(message);
    m_message->setVisible(!message.isEmpty());
    repositionMessage();
}

void FileView::repositionMessage()
{
    if (!m_message || m_message->isHidden())
        return;

    // From the viewport rather than the widget, Win7 keeping the column headers
    // visible over an empty folder and putting the message below them
    QAbstractItemView *view = currentView();
    const int top = view->viewport()->mapTo(this, QPoint(0, 0)).y() + kMessageTop;
    m_message->setGeometry(0, top, width(), m_message->sizeHint().height());
    m_message->raise();
}

void FileView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    repositionMessage();

    if (m_mode == Settings::ViewMode::Content) {
        auto *delegate = static_cast<ItemDelegate *>(m_icons->itemDelegate());
        const int width = m_icons->viewport()->width();
        delegate->setRowWidth(width);
        m_icons->setGridSize(QSize(width, kContentHeight));
    }
}
