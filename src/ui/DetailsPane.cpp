#include "DetailsPane.h"
#include "Assets.h"
#include "ComputerInfo.h"
#include "ComputerModel.h"
#include "FolderIcons.h"
#include "Win7Format.h"
#include "aero/capacitybar.h"
#include "aero/icons.h"
#include "aero/strips.h"
#include "aero/text.h"

#include <KIO/Global>

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

namespace {

// Measured on Win7's details pane at 96 DPI: the name in black, its second
// line and the labels in #5A6779 with the labels right-aligned, the values in
// #1E395B 6px after their labels, each column of values 133px wide (the width
// of the pane's capacity bar, which is 13px tall) with the next labels 5px
// after it, the first labels 10px after the name, and rows 18px apart
constexpr auto kNameText = "#000000";
constexpr auto kLabelText = "#5A6779";
constexpr auto kValueText = "#1E395B";
constexpr int kValueWidth = 133;
constexpr int kBarHeight = 13;
constexpr int kNameGap = 10;
constexpr int kLabelGap = 6;
constexpr int kColumnGap = 5;
constexpr int kRowSpacing = 2;

// A spare last column takes the rest of the width, packing the pairs left
constexpr int kFillColumn = 99;

class PaneCapacityBar : public QWidget {
public:
    explicit PaneCapacityBar(int percentUsed, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_percent(percentUsed)
    {
        setFixedSize(kValueWidth, kBarHeight);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        Aero::paintCapacityBar(&painter, rect(), m_percent, Explorer::Art::capacityBar());
    }

private:
    int m_percent;
};

} // namespace

DetailsPane::DetailsPane(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_strip = new Aero::InfoStrip();
    m_strip->setMinimumSize(0, kPaneHeight);
    m_strip->setMaximumHeight(kPaneHeight);

    // The strip's own icon is 32px; Win7's pane has a 48px one 16px in, with
    // the name 13px past it
    if (auto *stripLayout = qobject_cast<QHBoxLayout *>(m_strip->layout())) {
        stripLayout->setContentsMargins(16, 0, 16, 0);
        stripLayout->setSpacing(13);
        if (QLayoutItem *item = stripLayout->itemAt(0))
            m_icon = qobject_cast<QLabel *>(item->widget());
    }
    QHBoxLayout *bar = m_strip->childLayout();
    if (!m_icon) {
        m_icon = new QLabel;
        bar->addWidget(m_icon);
    }
    m_icon->setFixedSize(kIconSize, kIconSize);
    m_icon->setAlignment(Qt::AlignCenter);

    m_grid = new QGridLayout;
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setHorizontalSpacing(0);
    m_grid->setVerticalSpacing(kRowSpacing);

    m_primary = Aero::label(QString(), 9, kNameText);
    m_secondary = Aero::label(QString(), 9, kLabelText);
    for (QLabel *line : {m_primary, m_secondary}) {
        // A long file name is cut off rather than widening the window
        line->setMinimumWidth(1);
        line->setContentsMargins(0, 0, kNameGap, 0);
    }
    m_grid->addWidget(m_primary, 0, 0);
    m_grid->addWidget(m_secondary, 1, 0);

    // Both rows keep their height when a line is empty, so the name stays on
    // the first row level with the first pair
    const int lineHeight = m_primary->fontMetrics().height();
    m_grid->setRowMinimumHeight(0, lineHeight);
    m_grid->setRowMinimumHeight(1, lineHeight);
    m_grid->setColumnStretch(kFillColumn, 1);

    auto *centred = new QVBoxLayout;
    centred->setContentsMargins(0, 0, 0, 0);
    centred->addStretch(1);
    centred->addLayout(m_grid);
    centred->addStretch(1);
    bar->addLayout(centred, 1);

    root->addWidget(m_strip);
}

void DetailsPane::setIcon(const QIcon &icon)
{
    if (icon.isNull()) {
        m_icon->setPixmap(QPixmap());
        return;
    }
    m_icon->setPixmap(icon.pixmap(QSize(kIconSize, kIconSize), m_icon->devicePixelRatioF()));
}

void DetailsPane::clearProperties()
{
    qDeleteAll(m_propertyWidgets);
    m_propertyWidgets.clear();
}

void DetailsPane::showContent(const QIcon &icon, const QString &primary,
                             const QString &secondary)
{
    showProperties(icon, primary, secondary, {});
}

void DetailsPane::showProperties(const QIcon &icon, const QString &name,
                                 const QString &secondary, const QList<Property> &properties)
{
    clearProperties();
    setIcon(icon);
    m_primary->setText(name);
    m_secondary->setText(secondary);

    for (int i = 0; i < properties.size(); ++i) {
        const Property &property = properties.at(i);
        const int row = i % 2;
        const int column = 1 + (i / 2) * 2;

        QLabel *label = Aero::label(property.label, 9, kLabelText);
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        label->setContentsMargins(column > 1 ? kColumnGap : 0, 0, kLabelGap, 0);
        m_grid->addWidget(label, row, column);
        m_propertyWidgets.append(label);

        if (property.percentUsed >= 0) {
            auto *capacity = new PaneCapacityBar(property.percentUsed);
            m_grid->addWidget(capacity, row, column + 1, Qt::AlignLeft | Qt::AlignVCenter);
            m_propertyWidgets.append(capacity);
            continue;
        }

        QLabel *value = Aero::label(QString(), 9, kValueText);
        const QString shown =
            value->fontMetrics().elidedText(property.value, Qt::ElideRight, kValueWidth);
        value->setText(shown);
        if (shown != property.value)
            value->setToolTip(property.value);
        value->setFixedWidth(kValueWidth);
        m_grid->addWidget(value, row, column + 1);
        m_propertyWidgets.append(value);
    }
}

void DetailsPane::showFolderSummary(int itemCount, const QString &freeSpace)
{
    QString count;
    if (itemCount == 1)
        count = tr("1 item");
    else
        count = tr("%1 items").arg(itemCount);

    // inode-directory first, so the pane's folder is the list's yellow one
    // rather than the theme's blue "folder"
    showContent(FolderIcons::folder(), count, freeSpace);
}

void DetailsPane::showComputer()
{
    // Win7: the name, then Workgroup over Processor, then Memory
    showProperties(Aero::themeIcon({"computer", "computer-laptop"}), ComputerInfo::name(),
                   QString(),
                   {{tr("Workgroup:"), ComputerInfo::workgroup()},
                    {tr("Processor:"), ComputerInfo::processor()},
                    {tr("Memory:"), Win7Format::byteSize(ComputerInfo::installedMemory())}});
}

void DetailsPane::showDrive(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    const QString name = index.data(Qt::DisplayRole).toString();
    const QString type = index.siblingAtColumn(ComputerModel::Type).data().toString();
    const QString fileSystem = index.data(ComputerModel::FileSystemTypeRole).toString();

    // Win7's drive: Space used (the bar) over Space free, then Total size over
    // File system; BitLocker's status, its last pair, has no counterpart here
    QList<Property> properties;
    const auto total = index.data(ComputerModel::TotalSizeRole).toULongLong();
    if (index.data(ComputerModel::SizeKnownRole).toBool() && total > 0) {
        const auto available = index.data(ComputerModel::AvailableSizeRole).toULongLong();
        const int percentUsed = qRound(100.0 * double(total - available) / double(total));
        properties.append({tr("Space used:"), QString(), percentUsed});
        properties.append({tr("Space free:"), Win7Format::byteSize(available)});
        properties.append({tr("Total size:"), Win7Format::byteSize(total)});
    }
    if (!fileSystem.isEmpty() && fileSystem != type)
        properties.append({tr("File system:"), fileSystem});

    showProperties(icon, name, type, properties);
}

void DetailsPane::showMessage(const QString &message)
{
    showContent(Aero::themeIcon({"dialog-warning", "dialog-error"}), message, QString());
}

void DetailsPane::showSelection(const QList<KFileItem> &items)
{
    if (items.isEmpty())
        return;

    if (items.size() == 1) {
        const KFileItem &item = items.first();
        // A directory's size on disk is not the size of what it contains, so
        // Win7 shows the type instead
        QString detail = item.isDir() ? tr("File folder") : item.mimeComment();
        if (!item.isDir())
            detail = QStringLiteral("%1  •  %2").arg(detail,
                                                     Win7Format::byteSize(item.size()));
        showContent(FolderIcons::forItem(item), item.text(), detail);
        return;
    }

    KIO::filesize_t total = 0;
    bool anyDirs = false;
    for (const KFileItem &item : items) {
        if (item.isDir())
            anyDirs = true;
        else
            total += item.size();
    }

    // With a folder in the selection the total covers only the files
    QString detail = Win7Format::byteSize(total);
    if (anyDirs)
        detail = QStringLiteral("%1 (files only)").arg(detail);

    showContent(Aero::themeIcon({"edit-select-all", "folder"}),
               QStringLiteral("%1 items selected").arg(items.size()), detail);
}
