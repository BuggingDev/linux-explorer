#include "ComputerView.h"
#include "Assets.h"
#include "aero/capacitybar.h"
#include "ComputerModel.h"
#include "Win7Format.h"
#include "aero/text.h"
#include "aero/listview.h"
#include "aero/artwork.h"
#include "aero/palette.h"

#include <KIO/Global>

#include <QApplication>
#include <QDebug>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>
#include <QRubberBand>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTreeView>
#include <QVBoxLayout>

#include <functional>

namespace {

// The drive grid uses the available width and adds a column when a full tile fits.
constexpr int kMinTileWidth = 230;
constexpr int kMaxTileWidth = 300;
constexpr int kTileSpacingH = 10;
constexpr int kTileSpacingV = 8;
constexpr int kGridRightInset = 12;
constexpr int kTileIconInset = 7;
constexpr int kTileTextOffset = 46;
constexpr int kTileTextRight = 8;
constexpr int kNameCapTop = 8;
constexpr int kCapToBar = 5;
constexpr int kBarToCap = 4;
constexpr int kTileMinHeight = 58;

// The group heading, measured the same way: the triangle 14px left of the
// title, the title's capitals 21px above the first tile and 11px below the
// last tile of the group before
constexpr int kHeadingTextLeft = 14;
constexpr int kHeadingCapToTile = 21;
constexpr int kTileToHeadingCap = 11;
constexpr auto kHeadingText = "#1E3287";
constexpr auto kHeadingGlyph = "#262626";
constexpr auto kHeadingRule = "#E2E2E2";

constexpr int kIconGap = 10;
constexpr int kLineGap = 3;

// The minimum also leaves room around an icon with the standard font.
int tileHeight(const QFontMetrics &metrics)
{
    const int bottom = kNameCapTop + metrics.capHeight() + kCapToBar
        + Aero::kCapacityBarHeight + kBarToCap + metrics.capHeight() + metrics.descent() + 4;
    return qMax(kTileMinHeight, bottom);
}

// Where to put a line of text so that its capitals start at capTop
int lineTopForCap(const QFontMetrics &metrics, int capTop)
{
    return capTop - (metrics.ascent() - metrics.capHeight());
}

int contentHeight(const QFontMetrics &metrics)
{
    const int textHeight = metrics.height() + kLineGap + Aero::kCapacityBarHeight;
    return qMax(32, textHeight) + 10;
}

QModelIndex indexForUrl(const QAbstractItemModel *model, const QUrl &url)
{
    if (!url.isValid())
        return {};
    for (int row = 0; row < model->rowCount(); ++row) {
        const QModelIndex index = model->index(row, ComputerModel::Name);
        if (index.data(ComputerModel::UrlRole).toUrl() == url)
            return index;
    }
    return {};
}

// One heading's worth of drives, with no sorting of its own so the order stays
// the drive model's
class DriveFilter : public QSortFilterProxyModel {
public:
    DriveFilter(const QList<int> &categories, QObject *parent = nullptr)
        : QSortFilterProxyModel(parent)
        , m_categories(categories)
    {
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const QModelIndex index =
            sourceModel()->index(row, ComputerModel::Name, parent);
        return m_categories.contains(index.data(ComputerModel::CategoryRole).toInt());
    }

private:
    QList<int> m_categories;
};

// Win7's group heading: a triangle, the title with its count and a rule from
// just past the title to the edge. Clicking it folds the group away and turns
// the triangle into an outline pointing right, as Win7's grouped views do.
class GroupHeader : public QWidget {
public:
    explicit GroupHeader(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        Aero::setPointSize(this, 11);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    std::function<void(bool collapsed)> onToggled;

    void setText(const QString &text)
    {
        m_text = text;
        updateGeometry();
        update();
    }

    // The top of the title's capitals within this widget: what is left of the
    // 11px from the tiles of the group above once their 4px grid gap is counted
    static constexpr int kCapTop = kTileToHeadingCap - kTileSpacingV;

    // Down to the top of the first tile, 21px below the capitals, so the group's
    // tiles follow with no spacing of their own
    QSize sizeHint() const override
    {
        const QFontMetrics metrics(font());
        return QSize(kHeadingTextLeft + metrics.horizontalAdvance(m_text) + 24,
                     kCapTop + kHeadingCapToTile);
    }

    QSize minimumSizeHint() const override
    {
        return QSize(0, sizeHint().height());
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        m_collapsed = !m_collapsed;
        update();
        if (onToggled)
            onToggled(m_collapsed);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const QFontMetrics metrics(font());
        const int cap = kCapTop;
        const int baseline = cap + metrics.capHeight();
        const QColor glyph = Aero::Palette::rgb(kHeadingGlyph);

        // A 6x6 triangle on the capitals, filled pointing down and to the
        // right while open, an outline pointing right while folded
        const int glyphTop = cap + (metrics.capHeight() - 6) / 2 + 1;
        if (m_collapsed) {
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(glyph);
            painter.setBrush(Qt::NoBrush);
            painter.drawPolygon(QPolygon({QPoint(1, glyphTop - 1), QPoint(5, glyphTop + 3),
                                          QPoint(1, glyphTop + 7)}));
        } else {
            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setPen(Qt::NoPen);
            painter.setBrush(glyph);
            painter.drawPolygon(QPolygon({QPoint(6, glyphTop), QPoint(6, glyphTop + 6),
                                          QPoint(0, glyphTop + 6)}));
        }

        painter.setPen(Aero::Palette::rgb(kHeadingText));
        painter.drawText(kHeadingTextLeft, baseline, m_text);

        // The rule starts 7px past the title, level with its capitals plus 6
        const int ruleLeft = kHeadingTextLeft + metrics.horizontalAdvance(m_text) + 7;
        if (ruleLeft < width()) {
            painter.setPen(Aero::Palette::rgb(kHeadingRule));
            painter.drawLine(ruleLeft, cap + 6, width() - 1, cap + 6);
        }
    }

private:
    QString m_text;
    bool m_collapsed = false;
};

// What a tile or content row draws beside a drive's icon
struct DriveText {
    QString name;
    // How full it is, or the filesystem when the size is not known
    QString figures;
    // A disc's filesystem, on its own line under the figures
    QString fileSystem;
    bool sizeKnown = false;
    bool optical = false;
    int percentUsed = 0;
    QColor primary;
    QColor secondary;
};

void drawLine(QPainter *painter, const QFontMetrics &metrics, const QRect &area, int top,
              const QString &text, const QColor &color)
{
    painter->setPen(color);
    painter->drawText(QRect(area.left(), top, area.width(), metrics.height()),
                      Qt::AlignLeft | Qt::AlignTop,
                      metrics.elidedText(text, Qt::ElideRight, area.width()));
}

// Win7's tile text: the name, the capacity bar and "X free of Y" at the
// measured offsets; a disc has no bar but its filesystem under the figures
// ("0 bytes free of 383 MB", "UDF"), and a drive with no figures its name
// alone, or with one line under it, centred
void paintTileText(QPainter *painter, const QRect &area, const QFontMetrics &metrics,
                   const DriveText &drive)
{
    if (drive.sizeKnown && !drive.optical) {
        const int nameCap = area.top() + kNameCapTop;
        drawLine(painter, metrics, area, lineTopForCap(metrics, nameCap), drive.name,
                 drive.primary);

        const int barTop = nameCap + metrics.capHeight() + kCapToBar;
        const QRect barRect(area.left(), barTop, area.width(),
                            Aero::kCapacityBarHeight);
        Aero::paintCapacityBar(painter, barRect, drive.percentUsed,
                               Explorer::Art::capacityBar());

        const int figuresCap = barTop + Aero::kCapacityBarHeight + kBarToCap;
        drawLine(painter, metrics, area, lineTopForCap(metrics, figuresCap), drive.figures,
                 drive.secondary);
        return;
    }

    QStringList lines{drive.name};
    if (drive.sizeKnown)
        lines << drive.figures;
    if (drive.optical && !drive.fileSystem.isEmpty())
        lines << drive.fileSystem;
    else if (!drive.sizeKnown && !drive.figures.isEmpty())
        lines << drive.figures;

    const int lineHeight = metrics.height() + 1;
    int top = area.top() + (area.height() - lineHeight * int(lines.size())) / 2;
    for (int i = 0; i < lines.size(); ++i) {
        drawLine(painter, metrics, area, top, lines.at(i), i == 0 ? drive.primary : drive.secondary);
        top += lineHeight;
    }
}

// The name over its bar on the left, and the figures at the far edge
void paintContentText(QPainter *painter, const QRect &area, const QFontMetrics &metrics,
                      const DriveText &drive)
{
    const int lineHeight = metrics.height();
    const int barWidth = qMin(Aero::kCapacityBarWidth, area.width());
    const int figuresWidth = qMin(metrics.horizontalAdvance(drive.figures) + 16,
                                  area.width() / 2);
    const int leftWidth = qMax(60, area.width() - figuresWidth);

    int blockHeight = lineHeight;
    if (drive.sizeKnown)
        blockHeight += kLineGap + Aero::kCapacityBarHeight;

    const int y = area.top() + (area.height() - blockHeight) / 2;

    const QRect nameRect(area.left(), y, leftWidth, lineHeight);
    painter->setPen(drive.primary);
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                      metrics.elidedText(drive.name, Qt::ElideRight, leftWidth));

    if (drive.sizeKnown) {
        const QRect barRect(area.left(), y + lineHeight + kLineGap,
                            qMin(barWidth, leftWidth), Aero::kCapacityBarHeight);
        Aero::paintCapacityBar(painter, barRect, drive.percentUsed,
                               Explorer::Art::capacityBar());
    }

    const QRect figuresRect(area.left() + leftWidth, area.top(),
                            area.width() - leftWidth, area.height());
    painter->setPen(drive.secondary);
    painter->drawText(figuresRect, Qt::AlignRight | Qt::AlignVCenter,
                      metrics.elidedText(drive.figures, Qt::ElideRight, figuresWidth));
}

// The two layouts that carry a capacity bar, the rest showing none in Win7
// either and going through the base delegate untouched
class DriveDelegate : public QStyledItemDelegate {
public:
    enum Layout { Standard, Tile, Content };

    using QStyledItemDelegate::QStyledItemDelegate;

    void setLayout(Layout layout) { m_layout = layout; }
    void setRowWidth(int width) { m_rowWidth = width; }
    void setTileWidth(int width) { m_tileWidth = width; }

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override
    {
        switch (m_layout) {
        case Tile:
            return QSize(m_tileWidth, tileHeight(option.fontMetrics));
        case Content:
            return QSize(qMax(m_rowWidth, 160), contentHeight(option.fontMetrics));
        case Standard:
        default:
            return QStyledItemDelegate::sizeHint(option, index);
        }
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        if (m_layout == Standard) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        // The style still draws the row, so only the content is ours, hence
        // stripping the icon and text out first
        opt.text.clear();
        opt.icon = QIcon();
        opt.features &= ~QStyleOptionViewItem::HasDecoration;
        QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        const bool selected = opt.state & QStyle::State_Selected;
        const int iconSize = (m_layout == Tile) ? 38 : 32;

        QRect iconRect;
        QRect textArea;
        if (m_layout == Tile) {
            const QRect &tile = option.rect;
            iconRect = QRect(tile.left() + kTileIconInset,
                             tile.top() + (tile.height() - iconSize) / 2, iconSize, iconSize);
            const int textLeft = iconRect.left() + kTileTextOffset;
            textArea = QRect(textLeft, tile.top(), tile.right() - kTileTextRight - textLeft + 1, tile.height());
        } else {
            const QRect body = option.rect.adjusted(3, 4, -3, -4);
            iconRect = QRect(body.left(), body.top() + (body.height() - iconSize) / 2,
                             iconSize, iconSize);
            textArea = body.adjusted(iconSize + kIconGap, 0, 0, 0);
        }

        const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        const QIcon::Mode iconMode = selected ? QIcon::Selected : QIcon::Normal;
        icon.paint(painter, iconRect, Qt::AlignCenter, iconMode);

        if (textArea.width() <= 0)
            return;

        const DriveText drive = driveText(index, selected, opt.palette);

        painter->save();
        painter->setFont(opt.font);
        const QFontMetrics metrics(opt.font);
        if (m_layout == Tile)
            paintTileText(painter, textArea, metrics, drive);
        else
            paintContentText(painter, textArea, metrics, drive);
        painter->restore();
    }

private:
    static DriveText driveText(const QModelIndex &index, bool selected,
                               const QPalette &palette)
    {
        DriveText drive;
        drive.name = index.data(Qt::DisplayRole).toString();
        drive.sizeKnown = index.data(ComputerModel::SizeKnownRole).toBool();

        const auto total = index.data(ComputerModel::TotalSizeRole).toULongLong();
        const auto available = index.data(ComputerModel::AvailableSizeRole).toULongLong();

        // A pseudo filesystem can report nothing at all
        if (drive.sizeKnown && total > 0) {
            const double used = double(total - qMin(available, total));
            drive.percentUsed = qRound(100.0 * used / double(total));
        }

        // Unmounted or unreadable, so listed but with no figure to draw from;
        // the partition's filesystem stands in for the missing numbers
        drive.optical = index.data(ComputerModel::OpticalRole).toBool();
        drive.fileSystem = index.data(ComputerModel::FileSystemTypeRole).toString();
        if (drive.sizeKnown)
            drive.figures = Win7Format::freeOf(available, total);
        else
            drive.figures = drive.fileSystem;

        if (selected) {
            drive.primary = palette.color(QPalette::HighlightedText);
            drive.secondary = palette.color(QPalette::HighlightedText);
        } else {
            drive.primary = Aero::Palette::rgb(Aero::Palette::Text);
            drive.secondary = Aero::Palette::rgb(Aero::Palette::MutedText);
        }
        return drive;
    }

    Layout m_layout = Tile;
    int m_rowWidth = 400;
    int m_tileWidth = kMinTileWidth;
};

// One section's drives, and the page scrolls as a whole so a section is laid
// out at exactly the height its drives need and never scrolls on its own
class DriveList : public QListView {
public:
    explicit DriveList(QWidget *parent = nullptr)
        : QListView(parent)
    {
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    // Called when an arrow key ran off either end of this section
    std::function<bool(int)> onLeaveEdge;

    // Content rows span the viewport, so their width is restated on resize
    void setFullWidthRows(bool on) { m_fullWidthRows = on; }

    void setDriveGrid(bool on) { m_driveGrid = on; }

    void updateDriveGrid()
    {
        if (!m_driveGrid)
            return;
        const int width = qMax(1, viewport()->width() - kGridRightInset);
        const int count = model() ? model()->rowCount(rootIndex()) : 0;
        const int columns = qMax(1, qMin(count, width / (kMinTileWidth + kTileSpacingH)));
        const int cell = qMin(kMaxTileWidth + kTileSpacingH, width / columns);
        const QSize grid(cell, tileHeight(fontMetrics()) + kTileSpacingV);
        if (grid != gridSize()) {
            static_cast<DriveDelegate *>(itemDelegate())->setTileWidth(qMax(1, cell - kTileSpacingH));
            setGridSize(grid);
        }
    }

    // From the grid rather than the view's own hint, which reports the layout
    // already performed rather than the one for the width about to be given,
    // and so clipped a section that had wrapped
    QSize sizeHint() const override
    {
        const int count = model() ? model()->rowCount(rootIndex()) : 0;
        if (count == 0)
            return QSize(0, 0);

        const QSize grid = gridSize();
        const int width = qMax(1, viewport()->width()
                                   - (m_driveGrid ? kGridRightInset : 0));

        if (viewMode() == QListView::IconMode && isWrapping()) {
            const int cell = qMax(1, grid.width());
            const int perRow = qMax(1, width / cell);
            // Rounded up, so a part filled last row still counts
            const int rows = (count + perRow - 1) / perRow;
            return QSize(cell, rows * qMax(1, grid.height()));
        }

        int rowHeight = grid.height();
        if (rowHeight <= 0)
            rowHeight = qMax(1, sizeHintForRow(0));
        return QSize(width, count * rowHeight);
    }

    // A scroll area's own minimum is two scroll bars' worth, taller than a row
    // of tiles, and would pad every group out by the difference
    QSize minimumSizeHint() const override
    {
        return QSize(0, sizeHint().height());
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QListView::resizeEvent(event);

        if (m_fullWidthRows && gridSize().width() != viewport()->width()) {
            static_cast<DriveDelegate *>(itemDelegate())
                ->setRowWidth(viewport()->width());
            setGridSize(QSize(viewport()->width(), gridSize().height()));
        }
        updateDriveGrid();

        updateGeometry();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const QModelIndex before = currentIndex();
        QListView::keyPressEvent(event);

        if (!onLeaveEdge || !before.isValid() || currentIndex() != before)
            return;

        // The cursor did not move, so it was already at this section's edge,
        // and Win7's groups read as one continuous list to the arrow keys
        switch (event->key()) {
        case Qt::Key_Down:
        case Qt::Key_Right:
            onLeaveEdge(1);
            break;
        case Qt::Key_Up:
        case Qt::Key_Left:
            onLeaveEdge(-1);
            break;
        default:
            break;
        }
    }

private:
    bool m_fullWidthRows = false;
    bool m_driveGrid = false;
};

// The rubber band, a transparent layer over where the band is, so the sections
// paint beneath it and the mouse passes through to them
class BandLayer : public QWidget {
public:
    explicit BandLayer(QWidget *parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        QStyleOptionRubberBand option;
        option.initFrom(this);
        option.shape = QRubberBand::Rectangle;
        option.opaque = false;
        option.rect = rect();
        style()->drawControl(QStyle::CE_RubberBand, &option, &painter, this);
    }
};

} // namespace

ComputerView::ComputerView(ComputerModel *model, QWidget *parent)
    : QWidget(parent)
    , m_model(model)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_stack = new QStackedWidget;
    root->addWidget(m_stack);

    buildSections();
    buildDetailsView();

    // The section filters connect first and direct connections run in order,
    // so every proxy has already reset by now
    connect(m_model, &QAbstractItemModel::modelReset, this, [this] {
        updateSections();
        restoreSelection();
    });

    updateSections();
    applyMode();
}

void ComputerView::buildSections()
{
    m_scroll = new QScrollArea;
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setObjectName(QStringLiteral("computerScroll"));
    m_scroll->setStyleSheet(Aero::panelSheet(m_scroll->objectName(), Aero::Palette::Surface));

    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("computerContent"));
    content->setStyleSheet(Aero::panelSheet(content->objectName(), Aero::Palette::Surface));

    // The headings' triangles sit 10px from the pane's edge and the first
    // title's capitals 14px from its top, the headings holding the 7px above
    // their capitals themselves
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(8, 7, 18, 14);
    layout->setSpacing(0);

    addSection(layout, tr("Devices and Drives"), {ComputerModel::HardDiskDrives,
                                                 ComputerModel::RemovableStorage,
                                                 ComputerModel::PortableDevices});
    addSection(layout, tr("Network Location"), {ComputerModel::NetworkLocations});
    addSection(layout, tr("Other"), {ComputerModel::OtherItems});
    layout->addStretch(1);

    m_scroll->setWidget(content);
    m_stack->addWidget(m_scroll);

    // A rubber band from the empty space between the sections, which no one
    // section's view would start on its own
    m_scroll->viewport()->installEventFilter(this);
    m_bandLayer = new BandLayer(m_scroll->viewport());
    m_bandLayer->hide();
}

void ComputerView::addSection(QVBoxLayout *layout, const QString &title, const QList<int> &categories)
{
    Section section;
    section.title = title;

    section.container = new QWidget;
    auto *box = new QVBoxLayout(section.container);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(0);

    auto *header = new GroupHeader;
    section.heading = header;
    header->setText(title);
    box->addWidget(header);

    section.filter = new DriveFilter(categories, this);
    section.filter->setSourceModel(m_model);

    auto *list = new DriveList;
    header->onToggled = [list](bool collapsed) { list->setVisible(!collapsed); };
    section.view = list;
    list->setModel(section.filter);
    list->setModelColumn(ComputerModel::Name);
    list->setItemDelegate(new DriveDelegate(list));
    list->viewport()->installEventFilter(this);
    list->setFrameShape(QFrame::NoFrame);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);
    list->setSelectionRectVisible(true);
    list->setUniformItemSizes(true);
    // Everything downstream acts on a single drive
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    Aero::setPointSize(list, 9);
    // Align the tiles with the drive section rather than the window frame.
    auto *indent = new QHBoxLayout;
    indent->setContentsMargins(4, 0, 0, 0);
    indent->setSpacing(0);
    indent->addWidget(list);
    box->addLayout(indent);

    connect(list, &QAbstractItemView::activated, this, [this](const QModelIndex &index) {
        const QUrl url = urlAt(index);
        if (url.isValid())
            Q_EMIT urlActivated(url);
    });
    connect(list, &QWidget::customContextMenuRequested, this, [this, list](const QPoint &pos) {
        const QModelIndex index = list->indexAt(pos);
        if (index.isValid())
            setSelectedUrl(urlAt(index));
        // The empty space past the last drive still gets the page's own menu
        Q_EMIT contextMenuRequested(urlAt(index), list->viewport()->mapToGlobal(pos));
    });
    connect(list->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this, list] {
        const QModelIndexList picked = list->selectionModel()->selectedIndexes();
        // An empty selection is this view being cleared as another takes the
        // highlight rather than the user dropping it
        if (!picked.isEmpty())
            setSelectedUrl(urlAt(picked.first()));
    });
    list->onLeaveEdge = [this, list](int direction) {
        return stepToNeighbour(list, direction);
    };

    layout->addWidget(section.container);
    m_sections.append(section);
}

void ComputerView::buildDetailsView()
{
    m_details = new QTreeView;
    m_details->setModel(m_model);
    m_details->setContextMenuPolicy(Qt::CustomContextMenu);
    Aero::setPointSize(m_details, 9);
    Aero::configureListTree(m_details);
    m_details->setSelectionMode(QAbstractItemView::SingleSelection);

    // Win7 gives every column a fixed width and leaves the rest of the row
    // empty rather than stranding the last column at the window edge
    QHeaderView *header = m_details->header();
    header->setStretchLastSection(false);
    header->setSectionsMovable(true);
    m_details->setColumnWidth(ComputerModel::Name, 240);
    m_details->setColumnWidth(ComputerModel::Type, 130);
    m_details->setColumnWidth(ComputerModel::TotalSize, 100);
    m_details->setColumnWidth(ComputerModel::FreeSpace, 100);

    connect(m_details, &QAbstractItemView::activated, this, [this](const QModelIndex &index) {
        const QUrl url = urlAt(index);
        if (url.isValid())
            Q_EMIT urlActivated(url);
    });
    connect(m_details, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QModelIndex index = m_details->indexAt(pos);
        if (index.isValid())
            setSelectedUrl(urlAt(index));
        Q_EMIT contextMenuRequested(urlAt(index),
                                    m_details->viewport()->mapToGlobal(pos));
    });
    connect(m_details->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this] {
        const QModelIndexList picked = m_details->selectionModel()->selectedIndexes();
        if (!picked.isEmpty())
            setSelectedUrl(urlAt(picked.first()));
    });

    m_stack->addWidget(m_details);
}

void ComputerView::setViewMode(Settings::ViewMode mode)
{
    if (m_mode == mode)
        return;
    m_mode = mode;
    applyMode();
    Q_EMIT viewModeChanged(mode);
}

void ComputerView::focusView()
{
    if (m_mode == Settings::ViewMode::Details) {
        m_details->setFocus(Qt::TabFocusReason);
        return;
    }

    // The first section with drives in it, focusing a hidden one doing nothing
    for (const Section &section : std::as_const(m_sections)) {
        if (section.view && section.view->isVisible()) {
            section.view->setFocus(Qt::TabFocusReason);
            return;
        }
    }
}

void ComputerView::applyMode()
{
    if (m_mode == Settings::ViewMode::Details) {
        m_stack->setCurrentWidget(m_details);
        restoreSelection();
        return;
    }

    m_stack->setCurrentWidget(m_scroll);
    const int iconSize = Settings::iconSizeFor(m_mode);

    for (const Section &section : std::as_const(m_sections)) {
        auto *view = static_cast<DriveList *>(section.view);
        auto *delegate = static_cast<DriveDelegate *>(view->itemDelegate());
        const QFontMetrics metrics = view->fontMetrics();

        view->setIconSize(QSize(iconSize, iconSize));
        view->setFullWidthRows(m_mode == Settings::ViewMode::Content);
        view->setDriveGrid(m_mode == Settings::ViewMode::Tiles);

        switch (m_mode) {
        case Settings::ViewMode::List:
            // Win7 wraps this mode to the right, which a section cannot, the
            // page scrolling down so a wrapped column would run off the side
            delegate->setLayout(DriveDelegate::Standard);
            view->setViewMode(QListView::ListMode);
            view->setFlow(QListView::TopToBottom);
            view->setWrapping(false);
            view->setWordWrap(false);
            view->setTextElideMode(Qt::ElideRight);
            view->setGridSize(QSize());
            break;

        case Settings::ViewMode::Tiles:
            delegate->setLayout(DriveDelegate::Tile);
            view->setViewMode(QListView::IconMode);
            view->setFlow(QListView::LeftToRight);
            view->setWrapping(true);
            view->setWordWrap(false);
            view->updateDriveGrid();
            break;

        case Settings::ViewMode::Content:
            delegate->setLayout(DriveDelegate::Content);
            delegate->setRowWidth(view->viewport()->width());
            view->setViewMode(QListView::ListMode);
            view->setFlow(QListView::TopToBottom);
            view->setWrapping(false);
            view->setWordWrap(false);
            view->setGridSize(QSize(view->viewport()->width(), contentHeight(metrics)));
            break;

        default:
            // Room for two lines of wrapped name beneath the icon
            delegate->setLayout(DriveDelegate::Standard);
            view->setViewMode(QListView::IconMode);
            view->setFlow(QListView::LeftToRight);
            view->setWrapping(true);
            view->setWordWrap(true);
            view->setTextElideMode(Qt::ElideRight);
            view->setGridSize(QSize(qMax(iconSize + 24, 90),
                                    iconSize + 4 * metrics.height()));
            break;
        }

        view->updateGeometry();
    }

    restoreSelection();
}

void ComputerView::updateSections()
{
    for (const Section &section : std::as_const(m_sections)) {
        const int count = section.filter->rowCount();
        // A heading with no drives under it is not drawn at all
        section.container->setVisible(count > 0);
        static_cast<GroupHeader *>(section.heading)->setText(
            QStringLiteral("%1 (%2)").arg(section.title).arg(count));
        static_cast<DriveList *>(section.view)->updateDriveGrid();
        section.view->updateGeometry();
    }
}

QList<QAbstractItemView *> ComputerView::allViews() const
{
    QList<QAbstractItemView *> views;
    views.reserve(m_sections.size() + 1);
    for (const Section &section : m_sections)
        views.append(section.view);
    views.append(m_details);
    return views;
}

QUrl ComputerView::urlAt(const QModelIndex &index) const
{
    return index.data(ComputerModel::UrlRole).toUrl();
}

void ComputerView::setSelectedUrl(const QUrl &url)
{
    if (m_syncing || m_selectedUrl == url)
        return;
    m_selectedUrl = url;
    restoreSelection();
    Q_EMIT selectionChanged();
}

void ComputerView::restoreSelection()
{
    if (m_syncing)
        return;

    // Restating it clears the other views, reentering here through their own
    // selection signals
    m_syncing = true;
    const auto selectRow = QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows;
    for (QAbstractItemView *view : allViews()) {
        QItemSelectionModel *selection = view->selectionModel();
        const QModelIndex index = indexForUrl(view->model(), m_selectedUrl);
        if (index.isValid())
            selection->setCurrentIndex(index, selectRow);
        else
            selection->clearSelection();
    }
    m_syncing = false;
}

bool ComputerView::stepToNeighbour(QListView *from, int direction)
{
    int current = -1;
    for (int i = 0; i < m_sections.size(); ++i) {
        if (m_sections.at(i).view == from) {
            current = i;
            break;
        }
    }
    if (current < 0)
        return false;

    int next = current + direction;
    while (next >= 0 && next < m_sections.size()) {
        const Section &section = m_sections.at(next);
        const int rows = section.filter->rowCount();
        // A folded group is skipped, as its drives are out of sight
        if (section.container->isVisible() && section.view->isVisible() && rows > 0) {
            // Entering from above lands on the first drive and from below the last
            const int targetRow = (direction > 0) ? 0 : rows - 1;
            const QModelIndex target = section.filter->index(targetRow, ComputerModel::Name);
            section.view->setFocus();
            section.view->setCurrentIndex(target);
            return true;
        }
        next += direction;
    }
    return false;
}

void ComputerView::endBand()
{
    m_banding = false;
    m_bandLayer->hide();
    if (m_bandGrab)
        m_bandGrab->releaseMouse();
    m_bandGrab = nullptr;
}

bool ComputerView::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease)
        qWarning("BANDDBG cv type=%d watched=%s banding=%d", int(type), watched->metaObject()->className(), int(m_banding));
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove
        && type != QEvent::MouseButtonRelease)
        return QWidget::eventFilter(watched, event);

    auto *mouse = static_cast<QMouseEvent *>(event);
    QWidget *page = m_scroll->viewport();
    const QPoint at = page->mapFromGlobal(mouse->globalPosition().toPoint());

    switch (type) {
    case QEvent::MouseButtonPress: {
        if (mouse->button() != Qt::LeftButton)
            return false;
        if (watched != page) {
            // A press on a drive is the view's own to handle
            auto *view = qobject_cast<QAbstractItemView *>(watched->parent());
            const QPoint onView = view ? view->viewport()->mapFromGlobal(
                                             mouse->globalPosition().toPoint())
                                       : QPoint();
            if (!view || view->indexAt(onView).isValid())
                return false;
            view->setFocus(Qt::MouseFocusReason);
        }
        m_banding = true;
        m_bandMoved = false;
        m_bandOrigin = at;
        // Held for the drag, since a selection moving under the pointer can
        // cost the view the release
        m_bandGrab = qobject_cast<QWidget *>(watched);
        if (m_bandGrab)
            m_bandGrab->grabMouse();
        return true;
    }

    case QEvent::MouseMove:
        if (!m_banding)
            return false;
        // A release that never arrived, with no button held any more
        if (!(mouse->buttons() & Qt::LeftButton)) {
            endBand();
            return false;
        }
        // Under the drag distance it is still a click
        if (!m_bandMoved
            && (at - m_bandOrigin).manhattanLength() < QApplication::startDragDistance())
            return true;
        m_bandMoved = true;
        m_band = QRect(m_bandOrigin, at).normalized();
        m_bandLayer->setGeometry(m_band);
        m_bandLayer->show();
        m_bandLayer->raise();
        selectUnderBand();
        return true;

    case QEvent::MouseButtonRelease:
        if (!m_banding || mouse->button() != Qt::LeftButton)
            return false;
        endBand();
        // A click on empty space clears the selection, as a band touching nothing does
        if (!m_bandMoved)
            setSelectedUrl(QUrl());
        return true;

    default:
        return false;
    }
}

void ComputerView::selectUnderBand()
{
    QUrl hit;
    const QWidget *page = m_scroll->viewport();
    for (const Section &section : std::as_const(m_sections)) {
        if (!section.container->isVisible() || !section.view->isVisible())
            continue;
        for (int row = 0; row < section.filter->rowCount() && !hit.isValid(); ++row) {
            const QModelIndex index = section.filter->index(row, ComputerModel::Name);
            const QRect tile = section.view->visualRect(index);
            const QRect inPage(section.view->viewport()->mapTo(page, tile.topLeft()),
                               tile.size());
            if (inPage.intersects(m_band))
                hit = urlAt(index);
        }
        if (hit.isValid())
            break;
    }
    setSelectedUrl(hit);
}

int ComputerView::deviceCount() const
{
    return m_model->rowCount();
}

QModelIndex ComputerView::selectedIndex() const
{
    return indexForUrl(m_model, m_selectedUrl);
}

QModelIndex ComputerView::placeIndexFor(const QUrl &url) const
{
    return m_model->placeIndexFor(url);
}
