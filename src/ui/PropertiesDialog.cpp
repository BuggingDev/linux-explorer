#include "PropertiesDialog.h"
#include "DriveLabel.h"
#include "DiskUsageDialog.h"
#include "FolderIcons.h"
#include "MessageBoxes.h"
#include "Win7Format.h"
#include "aero/text.h"

#include "Settings.h"

#include <KApplicationTrader>
#include <KIO/CopyJob>
#include <KIO/DirectorySizeJob>
#include <KIO/FileUndoManager>
#include <KIO/Global>
#include <KOpenWithDialog>
#include <KPropertiesDialog>

#ifdef EXPLORER_HAS_FILEMETADATA
#include <KFileMetaData/ExtractorCollection>
#include <KFileMetaData/SimpleExtractionResult>
#endif

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QElapsedTimer>
#include <QFileDialog>
#include "SnapshotPath.h"
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTabWidget>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <optional>

#include <sys/stat.h>
#include <unistd.h>

namespace {

// Win7's Properties does not resize, and this is its size inside the frame.
// Wide enough for five tabs and a full date line, which the 362 it started
// at clipped both of
constexpr int kDialogWidth = 424;
constexpr int kDialogHeight = 450;

// Win7's buttons are all this size, wider labels included
constexpr int kButtonWidth = 75;
constexpr int kButtonHeight = 23;

// Where the labels start inside the tab, and how far the values sit from them
constexpr int kTabMargin = 14;
constexpr int kLabelColumnWidth = 62;
constexpr int kColumnGap = 10;

// Sampled from Win7's separator lines
constexpr auto kSeparatorColor = "#A0A0A0";

// Often enough that the numbers look like they are counting, without
// relaying out the labels on every file the walk passes
constexpr int kCountInterval = 150;

const QColor kUsedColor(0, 0, 211);
const QColor kFreeColor(210, 0, 210);

// The same space available to the user as in Computer. The cylinder is
// drawn in logical pixels, so its outline stays sharp on a scaled desktop.
class DriveChart final : public QWidget {
public:
    explicit DriveChart(qreal usedFraction)
        : m_usedAngle(qRound(usedFraction * 360 * 16))
    {
        setFixedSize(212, 112);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        for (int offset = 14; offset >= 0; --offset) {
            const QRectF oval(1, 1 + offset, width() - 2, height() - 16);
            painter.setBrush(offset ? kFreeColor.darker(160) : kFreeColor);
            painter.drawEllipse(oval);
            painter.setBrush(offset ? kUsedColor.darker(160) : kUsedColor);
            painter.drawPie(oval, 90 * 16, -m_usedAngle);
        }
        painter.setPen(QColor(40, 20, 60));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(1, 1, width() - 2, height() - 16));
    }

private:
    int m_usedAngle;
};

// Win7 writes a size as "10,1 MB (10 629 632 bytes)"
QString sizeText(KIO::filesize_t bytes)
{
    const QString shortText = Win7Format::byteSize(bytes);
    if (bytes < 1024)
        return shortText;
    const QString exact = QLocale::system().toString(qulonglong(bytes));
    return QObject::tr("%1 (%2 bytes)").arg(shortText, exact);
}

// Win7 gives the long date with the seconds, as in "14 July 2009, 05:20:08"
QString dateText(const QDateTime &when)
{
    const QLocale locale = QLocale::system();

    // The long time format ends in the time zone, which Win7 leaves off
    QString timeFormat = locale.timeFormat(QLocale::LongFormat);
    timeFormat.remove(QLatin1Char('t'));
    timeFormat = timeFormat.trimmed();

    const QString date = locale.toString(when.date(), QLocale::LongFormat);
    const QString time = locale.toString(when.time(), timeFormat);
    return QObject::tr("%1, %2").arg(date, time);
}

// Allocated blocks rather than the length, so a sparse or compressed file
// reads smaller here than its size, as it does on Windows
std::optional<KIO::filesize_t> sizeOnDisk(const QString &path)
{
    struct stat info;
    const QByteArray encoded = QFile::encodeName(path);
    if (::stat(encoded.constData(), &info) != 0)
        return std::nullopt;

    // st_blocks always counts 512 byte units, whatever the block size
    return KIO::filesize_t(info.st_blocks) * 512;
}

// Win7 names the type and then the extension, as in "Text Document (.txt)"
QString typeText(const KFileItem &item)
{
    if (item.isDir())
        return QObject::tr("File folder");

    const QString suffix = QFileInfo(item.name()).suffix();
    if (suffix.isEmpty())
        return item.mimeComment();

    return QObject::tr("%1 (.%2)").arg(item.mimeComment(), suffix);
}

// The values can be selected and copied, as the location often is
QLabel *valueLabel(const QString &text)
{
    QLabel *value = Aero::label(text);
    value->setTextFormat(Qt::PlainText);
    value->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    return value;
}

QCheckBox *check(const QString &text)
{
    auto *box = new QCheckBox(text);
    Aero::setPointSize(box, 9);
    return box;
}

// The folder's own .directory desktop entry, the Customize tab's storage:
// its Icon key is the folder's icon on KDE desktops, and ExplorerTemplate
// records which template was chosen so reopening the tab shows it back
QString directoryFilePath(const QString &folder)
{
    return QDir(folder).filePath(QStringLiteral(".directory"));
}

// [Desktop Entry] values from a folder's .directory, empty when there is none
QHash<QString, QString> readDirectoryEntries(const QString &folder)
{
    QHash<QString, QString> entries;
    QFile file(directoryFilePath(folder));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return entries;

    bool inEntry = false;
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inEntry = line.compare(QLatin1String("[Desktop Entry]"),
                                   Qt::CaseInsensitive) == 0;
            continue;
        }
        if (!inEntry)
            continue;
        const int equal = line.indexOf(QLatin1Char('='));
        if (equal > 0)
            entries.insert(line.left(equal).trimmed(),
                           line.mid(equal + 1).trimmed());
    }
    return entries;
}

// Sets the given keys in the [Desktop Entry] section, an empty value removing
// the key, every other line of the file left exactly as it was. The file is
// created when the folder has none yet
bool writeDirectoryEntries(const QString &folder,
                           const QHash<QString, QString> &entries)
{
    const QString path = directoryFilePath(folder);
    QStringList lines;
    QFile existing(path);
    if (existing.exists() && existing.open(QIODevice::ReadOnly | QIODevice::Text))
        lines = QString::fromUtf8(existing.readAll()).split(QLatin1Char('\n'));

    QHash<QString, QString> pending = entries;
    bool inEntry = false;
    bool sawSection = false;
    QStringList out;
    const auto flushPending = [&] {
        for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
            if (!it.value().isEmpty())
                out << QStringLiteral("%1=%2").arg(it.key(), it.value());
        }
        pending.clear();
    };

    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1Char('['))) {
            if (inEntry)
                flushPending();
            inEntry = trimmed.compare(QLatin1String("[Desktop Entry]"),
                                      Qt::CaseInsensitive) == 0;
            sawSection = sawSection || inEntry;
            out << line;
            continue;
        }
        if (inEntry) {
            const int equal = trimmed.indexOf(QLatin1Char('='));
            const QString key = equal > 0 ? trimmed.left(equal).trimmed() : QString();
            if (pending.contains(key)) {
                const QString value = pending.take(key);
                if (!value.isEmpty())
                    out << QStringLiteral("%1=%2").arg(key, value);
                continue;
            }
        }
        out << line;
    }
    if (inEntry)
        flushPending();
    if (!sawSection) {
        out.prepend(QStringLiteral("[Desktop Entry]"));
        flushPending();
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;
    file.write(out.join(QLatin1Char('\n')).toUtf8());
    if (!out.isEmpty())
        file.write("\n");
    return file.error() == QFileDevice::NoError;
}

#ifdef EXPLORER_HAS_FILEMETADATA
QString durationText(int seconds)
{
    if (seconds < 0)
        return {};
    const int hours = seconds / 3600;
    const int minutes = (seconds % 3600) / 60;
    const int secs = seconds % 60;
    return hours > 0
        ? QObject::tr("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0'))
                                  .arg(secs, 2, 10, QLatin1Char('0'))
        : QObject::tr("%1:%2").arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
}

// "Label\tValue" rows for the Details tab, from the desktop's extractors:
// image dimensions, media duration and tags, document page counts
QStringList extractDetailRows(const QString &path, const QString &mime)
{
    KFileMetaData::SimpleExtractionResult result(
        path, mime, KFileMetaData::ExtractionResult::ExtractMetaData);
    KFileMetaData::ExtractorCollection collection;
    for (KFileMetaData::Extractor *extractor : collection.fetchExtractors(mime)) {
        extractor->extract(&result);
    }

    const KFileMetaData::PropertyMultiMap properties = result.properties();
    const auto textOf = [&properties](KFileMetaData::Property::Property property) {
        const QList<QVariant> values = properties.values(property);
        QStringList parts;
        for (const QVariant &value : values) {
            const QString text = value.toString().trimmed();
            if (!text.isEmpty())
                parts << text;
        }
        return parts.join(QStringLiteral(", "));
    };

    QStringList rows;
    const auto addText = [&rows, &textOf](KFileMetaData::Property::Property property,
                                          const QString &label) {
        const QString value = textOf(property);
        if (!value.isEmpty())
            rows << QStringLiteral("%1\t%2").arg(label, value);
    };

    using Property = KFileMetaData::Property::Property;
    addText(Property::Title, QObject::tr("Title"));
    addText(Property::Artist, QObject::tr("Artist"));
    addText(Property::Album, QObject::tr("Album"));
    addText(Property::AlbumArtist, QObject::tr("Album Artist"));
    addText(Property::Composer, QObject::tr("Composer"));
    addText(Property::TrackNumber, QObject::tr("Track Number"));
    addText(Property::ReleaseYear, QObject::tr("Year"));
    addText(Property::Genre, QObject::tr("Genre"));

    const QString duration = textOf(Property::Duration);
    if (!duration.isEmpty()) {
        bool ok = false;
        const int seconds = duration.toInt(&ok);
        rows << QStringLiteral("%1\t%2").arg(QObject::tr("Length"),
                             ok ? durationText(seconds) : duration);
    }
    const QString bitrate = textOf(Property::BitRate);
    if (!bitrate.isEmpty())
        rows << QStringLiteral("%1\t%2 kbit/s").arg(QObject::tr("Bit rate"), bitrate);
    const QString rate = textOf(Property::SampleRate);
    if (!rate.isEmpty())
        rows << QStringLiteral("%1\t%2 Hz").arg(QObject::tr("Sample Rate"), rate);
    addText(Property::Channels, QObject::tr("Channels"));

    const QString width = textOf(Property::Width);
    const QString height = textOf(Property::Height);
    if (!width.isEmpty() || !height.isEmpty()) {
        rows << QStringLiteral("%1\t%2 x %3").arg(QObject::tr("Dimensions"),
                                                  width.isEmpty() ? QStringLiteral("?") : width,
                                                  height.isEmpty() ? QStringLiteral("?") : height);
    }

    const auto addCount = [&rows, &textOf](Property property, const QString &label) {
        const QString value = textOf(property);
        if (!value.isEmpty())
            rows << QStringLiteral("%1\t%2").arg(label, value);
    };
    addCount(Property::PageCount, QObject::tr("Pages"));
    addCount(Property::WordCount, QObject::tr("Words"));
    addCount(Property::LineCount, QObject::tr("Lines"));

    addText(Property::Author, QObject::tr("Author"));
    addText(Property::Subject, QObject::tr("Subject"));
    addText(Property::Description, QObject::tr("Description"));
    addText(Property::Comment, QObject::tr("Comment"));
    addText(Property::Keywords, QObject::tr("Tags"));
    addText(Property::Manufacturer, QObject::tr("Camera Manufacturer"));
    addText(Property::Model, QObject::tr("Camera Model"));

    const QList<QVariant> taken = properties.values(Property::ImageDateTime);
    if (!taken.isEmpty() && taken.first().canConvert<QDateTime>())
        rows << QStringLiteral("%1\t%2").arg(QObject::tr("Date Taken"),
                                             dateText(taken.first().toDateTime()));
    return rows;
}
#endif

// "Label\tSnapshot path" rows for the Previous Versions tab, from every
// snapper config; empty when snapper or its snapshots are not there
QStringList snapshotVersionRows(const QString &itemPath)
{
    QStringList rows;
    if (QStandardPaths::findExecutable(QStringLiteral("snapper")).isEmpty())
        return {QObject::tr("Snapper is not installed.")};

    bool failed = false;
    QElapsedTimer timer;
    timer.start();
    const auto run = [&failed, &timer](const QStringList &arguments) {
        QProcess process;
        process.start(QStringLiteral("snapper"), arguments);
        if (!process.waitForStarted(1500)
            || !process.waitForFinished(int(std::max<qint64>(0, 10000 - timer.elapsed())))
            || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            failed = true;
            return QString();
        }
        return QString::fromUtf8(process.readAllStandardOutput());
    };

    // Read the config names directly. Formatted command output is localized.
    const QDir directory(QStringLiteral("/etc/snapper/configs"));
    if (!directory.isReadable())
        return {QObject::tr("Cannot read Snapper configurations.")};
    const QStringList configs = directory.entryList(QDir::Files | QDir::NoSymLinks);
    for (const QString &config : configs) {
        if (timer.elapsed() >= 10000) {
            failed = true;
            break;
        }
        QString subvolume;
        QFile configFile(QStringLiteral("/etc/snapper/configs/%1").arg(config));
        if (configFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream stream(&configFile);
            while (!stream.atEnd()) {
                const QString line = stream.readLine();
                if (line.startsWith(QStringLiteral("SUBVOLUME=")))
                    subvolume = line.mid(10).trimmed().remove(QLatin1Char('"'));
            }
        }
        if (!QDir::isAbsolutePath(subvolume)) {
            failed = true;
            continue;
        }
        if (snapshotItemPath(subvolume, itemPath, 1).isEmpty())
            continue;
        const QString output = run({QStringLiteral("-c"), config,
                                    QStringLiteral("list")});
        for (const QString &rawLine : output.split(QLatin1Char('\n'))) {
            const QString line = rawLine.simplified();
            const QStringList fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (fields.isEmpty())
                continue;
            bool numeric = false;
            const int number = fields.first().section(QLatin1Char('|'), 0, 0).remove(QLatin1Char('*')).toInt(&numeric);
            if (!numeric || number == 0)
                continue;   // the header, and the current snapshot itself

            const QString snapshotPath = snapshotItemPath(subvolume, itemPath, number);
            if (snapshotPath.isEmpty() || !QFileInfo::exists(snapshotPath))
                continue;
            rows << QStringLiteral("%1\t%2")
                        .arg(line, snapshotPath);
        }
    }
    if (failed)
        rows << QObject::tr("Snapshot query failed. Results may be incomplete.");
    return rows;
}

} // namespace

PropertiesDialog::PropertiesDialog(const KFileItem &item, QWidget *parent)
    : QDialog(parent)
    , m_item(item)
{
    // Win7 names the window after the file, as in "Notes.txt Properties"
    setWindowTitle(tr("%1 Properties").arg(item.name()));
    setWindowIcon(FolderIcons::forItem(item));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(7, 7, 7, 9);
    root->setSpacing(9);

    auto *tabs = new QTabWidget;
    Aero::setPointSize(tabs, 9);
    const bool folder = m_item.isDir() && m_item.url().isLocalFile();
    const QStorageInfo volume = folder ? QStorageInfo(item.localPath()) : QStorageInfo();
    const bool drive = folder && volume.rootPath() == QDir::cleanPath(item.localPath());
    tabs->addTab(drive ? buildDriveTab(volume) : buildGeneralTab(), tr("&General"));
    // Opening General must not also start a metadata extractor, getfacl and
    // a snapshot search. Each of those pages is built on its first visit.
    const auto addPage = [this, tabs](const QString &title, QWidget *(PropertiesDialog::*build)()) {
        auto *page = new QWidget;
        tabs->addTab(page, title);
        connect(tabs, &QTabWidget::currentChanged, page, [this, tabs, page, build](int index) {
            if (tabs->widget(index) != page || page->layout())
                return;
            auto *layout = new QVBoxLayout(page);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->addWidget((this->*build)());
        });
    };
    addPage(tr("&Security"), &PropertiesDialog::buildSecurityTab);
    if (!drive) {
        addPage(tr("&Details"), &PropertiesDialog::buildDetailsTab);
        addPage(tr("Previous &Versions"), &PropertiesDialog::buildPreviousVersionsTab);
        if (folder)
            tabs->addTab(buildCustomizeTab(), tr("C&ustomize"));
    }
    root->addWidget(tabs, 1);

    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(8);
    buttons->addStretch(1);

    m_ok = new QPushButton(tr("OK"));
    m_cancel = new QPushButton(tr("Cancel"));
    m_apply = new QPushButton(tr("&Apply"));
    m_ok->setDefault(true);
    // Win7 starts with Apply greyed and enables it once something is touched
    m_apply->setEnabled(false);
    for (QPushButton *button : {m_ok, m_cancel, m_apply}) {
        Aero::setPointSize(button, 9);
        button->setFixedSize(kButtonWidth, kButtonHeight);
        buttons->addWidget(button);
    }
    root->addLayout(buttons);

    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    setFixedSize(kDialogWidth, kDialogHeight);

    auto *copyPath = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), this);
    connect(copyPath, &QShortcut::activated, this, [this] {
        // Quoted, as on the clipboard in Explorer, so a path with spaces
        // pastes as one argument.
        QApplication::clipboard()->setText(
            QStringLiteral("\"%1\"").arg(m_item.localPath()));
    });
    if (drive) {
        connect(m_ok, &QPushButton::clicked, this, &QDialog::accept);
        return;
    }
    connect(m_ok, &QPushButton::clicked, this, [this] {
        applyChanges(true);
    });
    connect(m_apply, &QPushButton::clicked, this, [this] {
        applyChanges(false);
    });

    auto *rename = new QShortcut(QKeySequence(Qt::Key_F2), this);
    connect(rename, &QShortcut::activated, this, [this, tabs] {
        tabs->setCurrentIndex(0);
        m_name->setFocus();
        const int dot = m_name->text().lastIndexOf(QLatin1Char('.'));
        m_name->setSelection(0, !m_item.isDir() && dot > 0 ? dot : m_name->text().size());
    });

    const auto touched = [this] {
        const bool customize = m_templateCombo && (m_templateCombo->currentIndex() != m_originalTemplate
            || m_iconCombo->currentIndex() != m_originalIcon);
        const bool readOnly = !m_item.isWritable();
        m_apply->setEnabled(m_ok->isEnabled() && (customize || m_name->text() != m_item.name()
            || m_hidden->isChecked() != m_item.isHidden() || m_readOnly->isChecked() != readOnly));
    };
    connect(m_readOnly, &QCheckBox::toggled, this, touched);
    connect(m_hidden, &QCheckBox::toggled, this, touched);
    connect(m_name, &QLineEdit::textEdited, this, touched);
    if (m_templateCombo) {
        connect(m_templateCombo, &QComboBox::currentIndexChanged, this, touched);
        connect(m_iconCombo, &QComboBox::currentIndexChanged, this, touched);
        connect(m_iconCombo, &QComboBox::currentIndexChanged, this, [this](int) {
            const QString icon = m_iconCombo->currentData().toString();
            m_iconPreview->setPixmap((icon.isEmpty() ? windowIcon()
                : QIcon::fromTheme(icon, windowIcon())).pixmap(32, 32));
        });
    }

    if (folder)
        startCounting();
}

PropertiesDialog::~PropertiesDialog()
{
    // Closing the dialog partway through a big folder would otherwise leave
    // the walk running with nobody to read the answer
    if (m_sizeJob)
        m_sizeJob->kill();
}

QWidget *PropertiesDialog::buildDriveTab(const QStorageInfo &volume)
{
    QString name = volume.name();
    if (name.isEmpty()) {
        const QString device = QFileInfo(QFile::decodeName(volume.device())).fileName();
        name = device.isEmpty() ? tr("Local Disk") : tr("Local Disk (%1)").arg(device);
    }
    for (const auto &windows : DriveLabel::mountedWindowsDrives()) {
        if (QDir::cleanPath(windows.url.toLocalFile()) == volume.rootPath()) {
            name = windows.name;
            break;
        }
    }
    setWindowTitle(tr("%1 Properties").arg(name));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("drive-harddisk"), windowIcon()));

    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(kTabMargin, 12, kTabMargin, kTabMargin);
    layout->setSpacing(9);
    auto *header = new QHBoxLayout;
    auto *icon = new QLabel;
    icon->setPixmap(windowIcon().pixmap(32, 32));
    icon->setFixedWidth(kLabelColumnWidth);
    header->addWidget(icon);
    auto *label = new QLineEdit(name);
    label->setReadOnly(true);
    label->setCursorPosition(0);
    header->addWidget(label, 1);
    layout->addLayout(header);
    layout->addWidget(Aero::hairline(kSeparatorColor));

    auto *info = new QGridLayout;
    info->setHorizontalSpacing(kColumnGap);
    int row = 0;
    addRow(info, row, tr("Location:"), volume.rootPath());
    addRow(info, row, tr("File system:"), QString::fromLatin1(volume.fileSystemType()).toUpper());
    layout->addLayout(info);
    layout->addWidget(Aero::hairline(kSeparatorColor));

    const qint64 total = volume.bytesTotal();
    const qint64 available = volume.bytesAvailable();
    if (volume.isReady() && total > 0 && available >= 0 && available <= total) {
        auto *sizes = new QGridLayout;
        sizes->setHorizontalSpacing(7);
        sizes->setVerticalSpacing(7);
        sizes->setColumnStretch(2, 1);
        const auto addSize = [sizes](int index, const QColor &color, const QString &key, qint64 bytes) {
            if (color.isValid()) {
                QPixmap swatch(14, 14);
                swatch.fill(color);
                auto *square = new QLabel;
                square->setPixmap(swatch);
                sizes->addWidget(square, index, 0);
            }
            sizes->addWidget(Aero::label(key), index, 1);
            const QString exact = tr("%1 bytes").arg(QLocale::system().toString(bytes));
            sizes->addWidget(valueLabel(exact), index, 2, Qt::AlignRight);
            sizes->addWidget(valueLabel(Win7Format::byteSize(bytes)), index, 3, Qt::AlignRight);
        };
        addSize(0, kUsedColor, tr("Used space:"), total - available);
        addSize(1, kFreeColor, tr("Free space:"), available);
        sizes->addWidget(Aero::hairline(kSeparatorColor), 2, 0, 1, 4);
        addSize(3, QColor(), tr("Capacity:"), total);
        layout->addLayout(sizes);
        auto *chart = new DriveChart(qreal(total - available) / total);
        chart->setToolTip(Win7Format::freeOf(available, total));
        layout->addWidget(chart, 0, Qt::AlignHCenter);
    } else {
        layout->addWidget(Aero::label(tr("Disk space information is unavailable.")));
    }
    layout->addStretch();
    auto *buttons = new QHBoxLayout;
    auto *usage = new QPushButton(tr("Disk &usage..."));
    auto *advanced = new QPushButton(tr("&More properties..."));
    buttons->addStretch();
    buttons->addWidget(usage);
    buttons->addWidget(advanced);
    layout->addLayout(buttons);
    connect(usage, &QPushButton::clicked, this, [this] {
        DiskUsageDialog dialog(m_item.url(), this);
        dialog.exec();
    });
    connect(advanced, &QPushButton::clicked, this, [this] {
        KPropertiesDialog dialog(KFileItemList{m_item}, this);
        dialog.exec();
    });
    return page;
}

QWidget *PropertiesDialog::buildGeneralTab()
{
    auto *page = new QWidget;
    auto *grid = new QGridLayout(page);
    grid->setContentsMargins(kTabMargin, 12, kTabMargin, kTabMargin);
    grid->setHorizontalSpacing(kColumnGap);
    grid->setVerticalSpacing(10);
    grid->setColumnMinimumWidth(0, kLabelColumnWidth);
    grid->setColumnStretch(1, 1);

    int row = 0;

    grid->addWidget(buildHeader(), row, 0, 1, 2);
    ++row;
    addSeparator(grid, row);

    // Folders and files word the first row differently, and a file adds
    // the program it opens in
    if (m_item.isDir()) {
        addRow(grid, row, tr("Type:"), typeText(m_item));
    } else {
        addRow(grid, row, tr("Type of file:"), typeText(m_item));

        // Centred rather than on the top line, the Change... button making
        // this row taller than the others
        auto *opensWithKey = Aero::label(tr("Opens with:"));
        grid->addWidget(opensWithKey, row, 0, Qt::AlignLeft | Qt::AlignVCenter);
        grid->addWidget(buildOpensWith(), row, 1);
        ++row;
    }
    addSeparator(grid, row);

    // A borderless read-only box, as Win7's is, so a long path can be
    // scrolled through and copied instead of being cut off
    const QString parentFolder = QFileInfo(m_item.localPath()).absolutePath();
    auto *location = new QLineEdit(parentFolder);
    Aero::setPointSize(location, 9);
    location->setReadOnly(true);
    location->setFrame(false);
    location->setStyleSheet(
        QStringLiteral("QLineEdit { color: %1; background: transparent;"
                       " border: none; padding: 0; border-image: none; }")
            .arg(QLatin1String(Aero::Palette::Text)));
    // Qt keeps a small margin inside every text box, which would set the path
    // a little to the right of the values under it
    location->setTextMargins(-2, 0, 0, 0);
    location->setCursorPosition(0);
    location->setToolTip(parentFolder.toHtmlEscaped());
    grid->addWidget(Aero::label(tr("Location:")), row, 0,
                    Qt::AlignLeft | Qt::AlignTop);
    grid->addWidget(location, row, 1, Qt::AlignTop);
    ++row;

    // A folder's three start at nothing and count up, see startCounting()
    if (m_item.isDir()) {
        m_sizeValue = addRow(grid, row, tr("Size:"), sizeText(0));
        m_sizeOnDiskValue = addRow(grid, row, tr("Size on disk:"), sizeText(0));
        m_containsValue = addRow(grid, row, tr("Contains:"), QString());
    } else {
        addRow(grid, row, tr("Size:"), sizeText(m_item.size()));

        const std::optional<KIO::filesize_t> onDisk =
            sizeOnDisk(m_item.localPath());
        if (onDisk)
            addRow(grid, row, tr("Size on disk:"), sizeText(*onDisk));
    }
    addSeparator(grid, row);

    // Win7 shows a folder's creation date only, and a filesystem that never
    // recorded one leaves the row out rather than inventing it
    const QDateTime created = m_item.time(KFileItem::CreationTime);
    if (created.isValid())
        addRow(grid, row, tr("Created:"), dateText(created));

    if (!m_item.isDir()) {
        const QDateTime modified = m_item.time(KFileItem::ModificationTime);
        if (modified.isValid())
            addRow(grid, row, tr("Modified:"), dateText(modified));

        const QDateTime accessed = m_item.time(KFileItem::AccessTime);
        if (accessed.isValid())
            addRow(grid, row, tr("Accessed:"), dateText(accessed));
    }
    addSeparator(grid, row);

    // On Linux, read-only is whether you may write to it, and hidden is a
    // name starting with a dot
    m_readOnly = check(tr("&Read-only"));
    m_readOnly->setChecked(!m_item.isWritable());
    m_hidden = check(tr("&Hidden"));
    m_hidden->setChecked(m_item.isHidden());

    // Only the owner may change a file's permissions, and hiding renames it,
    // which needs the folder it is in to be writable, so a box that could
    // only ever fail is greyed instead
    const QFileInfo info(m_item.localPath());
    const bool ownsIt = info.ownerId() == ::getuid();
    const bool canRename = QFileInfo(info.absolutePath()).isWritable();
    m_readOnly->setEnabled(ownsIt);
    m_hidden->setEnabled(canRename);

    auto *attributes = new QWidget;
    auto *attributesLayout = new QHBoxLayout(attributes);
    attributesLayout->setContentsMargins(0, 0, 0, 0);
    attributesLayout->setSpacing(16);
    attributesLayout->addWidget(m_readOnly);
    attributesLayout->addWidget(m_hidden);
    attributesLayout->addStretch(1);

    auto *attributesKey = Aero::label(tr("Attributes:"));
    grid->addWidget(attributesKey, row, 0, Qt::AlignLeft | Qt::AlignVCenter);
    grid->addWidget(attributes, row, 1);
    ++row;

    // Everything above keeps to the top, the space taking up the rest
    grid->setRowStretch(row, 1);

    return page;
}

QWidget *PropertiesDialog::buildDetailsTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(kTabMargin, 12, kTabMargin, kTabMargin);
    layout->setSpacing(10);

    auto *holder = new QWidget;
    m_detailsGrid = new QGridLayout(holder);
    m_detailsGrid->setContentsMargins(0, 0, 0, 0);
    m_detailsGrid->setHorizontalSpacing(kColumnGap);
    m_detailsGrid->setVerticalSpacing(8);
    m_detailsGrid->setColumnMinimumWidth(0, kLabelColumnWidth + 36);
    m_detailsGrid->setColumnStretch(1, 1);
    m_detailsGrid->setAlignment(Qt::AlignTop);

    int firstDetail = 0;
    const QFileInfo info(m_item.localPath());
    auto *name = addRow(m_detailsGrid, firstDetail, tr("Name:"), m_item.name());
    connect(this, &QWidget::windowTitleChanged, name, [this, name] {
        name->setText(m_item.name());
    });
    addRow(m_detailsGrid, firstDetail, tr("Folder path:"), info.absolutePath());
    addRow(m_detailsGrid, firstDetail, tr("Type:"), typeText(m_item));
    if (info.lastModified().isValid())
        addRow(m_detailsGrid, firstDetail, tr("Date modified:"), dateText(info.lastModified()));
    if (!info.owner().isEmpty())
        addRow(m_detailsGrid, firstDetail, tr("Owner:"), info.owner());
    if (info.isSymLink())
        addRow(m_detailsGrid, firstDetail, tr("Target:"), info.symLinkTarget());

    auto *scroll = new QScrollArea;
    scroll->setWidget(holder);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    layout->addWidget(scroll, 1);

    m_detailsStatus = Aero::label(tr("Reading details..."));
    layout->addWidget(m_detailsStatus);

    const auto fillRows = [this, firstDetail](const QStringList &rows) {
        int row = firstDetail;
        for (const QString &entry : rows) {
            const int split = entry.indexOf(QLatin1Char('\t'));
            if (split > 0)
                addRow(m_detailsGrid, row, entry.left(split) + QLatin1Char(':'), entry.mid(split + 1));
        }
        m_detailsStatus->hide();
    };

    if (m_item.isDir() || !m_item.isLocalFile()) {
        m_detailsStatus->hide();
        return page;
    }

#ifdef EXPLORER_HAS_FILEMETADATA
    const QString path = m_item.localPath();
    const QString mime = m_item.mimetype();
    // Not parented to the dialog: closing the dialog while the extraction
    // is still running must not destroy the watcher under its live future.
    // The watcher owns itself and deletes itself when the future lands; a
    // QPointer says whether there is still a dialog to fill.
    auto *watcher = new QFutureWatcher<QStringList>;
    const QPointer<PropertiesDialog> self(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, watcher,
            [watcher, self, fillRows] {
        if (self) {
            const QStringList rows = watcher->result();
            fillRows(rows);
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([path, mime] {
        return extractDetailRows(path, mime);
    }));
#else
    // Without KFileMetaData the image size is the one detail worth the
    // synchronous read, already in memory in thumbnail form
    QStringList rows;
    QImageReader reader(m_item.localPath());
    const QSize size = reader.size();
    if (!size.isEmpty()) {
        rows << QStringLiteral("%1\t%2 x %3")
                    .arg(tr("Dimensions"))
                    .arg(size.width())
                    .arg(size.height());
    }
    fillRows(rows);
#endif
    return page;
}

QWidget *PropertiesDialog::buildCustomizeTab()
{
    auto *page = new QWidget;
    auto *grid = new QGridLayout(page);
    grid->setContentsMargins(kTabMargin, 12, kTabMargin, kTabMargin);
    grid->setHorizontalSpacing(kColumnGap);
    grid->setVerticalSpacing(10);
    grid->setColumnMinimumWidth(0, kLabelColumnWidth + 36);
    grid->setColumnStretch(1, 1);

    const QHash<QString, QString> entries =
        readDirectoryEntries(m_item.localPath());
    const QString templateId =
        entries.value(QStringLiteral("ExplorerTemplate"), QStringLiteral("general"));
    const QString iconName = entries.value(QStringLiteral("Icon"));

    int row = 0;
    grid->addWidget(Aero::label(tr("Folder template:")), row, 0, 1, 2);
    ++row;

    m_templateCombo = new QComboBox;
    Aero::setPointSize(m_templateCombo, 9);
    const struct {
        const char *id;
        const char *label;
    } templates[] = {
        {"general", QT_TR_NOOP("General items")},
        {"documents", QT_TR_NOOP("Documents")},
        {"music", QT_TR_NOOP("Music")},
        {"pictures", QT_TR_NOOP("Pictures")},
        {"videos", QT_TR_NOOP("Videos")},
    };
    for (const auto &entry : templates)
        m_templateCombo->addItem(tr(entry.label), QLatin1String(entry.id));
    const int templateIndex = m_templateCombo->findData(templateId);
    m_templateCombo->setCurrentIndex(templateIndex >= 0 ? templateIndex : 0);
    m_originalTemplate = m_templateCombo->currentIndex();
    grid->addWidget(m_templateCombo, row, 0, 1, 2);
    ++row;

    grid->addWidget(Aero::hairline(kSeparatorColor), row, 0, 1, 2);
    ++row;
    grid->addWidget(Aero::label(tr("Folder picture:")), row, 0, 1, 2);
    ++row;

    m_iconPreview = new QLabel;
    m_iconPreview->setFixedSize(32, 32);
    m_iconPreview->setAlignment(Qt::AlignCenter);
    m_iconPreview->setPixmap((iconName.isEmpty() ? windowIcon()
        : QIcon::fromTheme(iconName, windowIcon())).pixmap(32, 32));
    grid->addWidget(m_iconPreview, row, 0, Qt::AlignLeft | Qt::AlignTop);

    m_iconCombo = new QComboBox;
    Aero::setPointSize(m_iconCombo, 9);
    m_iconCombo->addItem(tr("(Default)"), QString());
    const struct {
        const char *name;
        const char *icon;
    } icons[] = {
        {QT_TR_NOOP("Folder"), "folder"},
        {QT_TR_NOOP("Documents"), "folder-documents"},
        {QT_TR_NOOP("Music"), "folder-music"},
        {QT_TR_NOOP("Pictures"), "folder-pictures"},
        {QT_TR_NOOP("Videos"), "folder-videos"},
        {QT_TR_NOOP("Downloads"), "folder-downloads"},
        {QT_TR_NOOP("Home"), "user-home"},
    };
    for (const auto &entry : icons)
        m_iconCombo->addItem(tr(entry.name), QLatin1String(entry.icon));
    const int iconIndex = m_iconCombo->findData(iconName);
    m_iconCombo->setCurrentIndex(iconIndex >= 0 ? iconIndex : 0);
    m_originalIcon = m_iconCombo->currentIndex();
    grid->addWidget(m_iconCombo, row, 1);
    ++row;
    grid->setRowStretch(row, 1);

    return page;
}

bool PropertiesDialog::applyCustomize()
{
    if (!m_item.isDir() || !m_templateCombo || !m_iconCombo)
        return true;

    // OK after inspecting a folder must not create .directory or change its
    // view. Preserve an existing custom icon when only the template changed.
    const bool templateChanged = m_templateCombo->currentIndex() != m_originalTemplate;
    const bool iconChanged = m_iconCombo->currentIndex() != m_originalIcon;
    if (!templateChanged && !iconChanged)
        return true;

    const QString templateId = m_templateCombo->currentData().toString();
    Settings::ViewMode mode = Settings::ViewMode::MediumIcons;
    if (templateId == QLatin1String("pictures")
        || templateId == QLatin1String("videos"))
        mode = Settings::ViewMode::LargeIcons;
    else if (templateId == QLatin1String("documents")
             || templateId == QLatin1String("music"))
        mode = Settings::ViewMode::Details;
    QHash<QString, QString> entries;
    entries.insert(QStringLiteral("Type"), QStringLiteral("Directory"));
    if (templateChanged)
        entries.insert(QStringLiteral("ExplorerTemplate"), templateId);
    if (iconChanged)
        entries.insert(QStringLiteral("Icon"), m_iconCombo->currentData().toString());
    if (!writeDirectoryEntries(m_item.localPath(), entries)) {
        MessageBoxes::showError(
            this, tr("Error Applying Folder Settings"),
            tr("Cannot write the folder settings to %1.")
                .arg(m_item.localPath()));
        return false;
    }
    if (templateChanged)
        Settings::setViewModeFor(m_item.url(), mode);
    m_originalTemplate = m_templateCombo->currentIndex();
    m_originalIcon = m_iconCombo->currentIndex();
    return true;
}

QWidget *PropertiesDialog::buildSecurityTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(kTabMargin, 12, kTabMargin, kTabMargin);
    layout->setSpacing(10);

    auto *intro = Aero::label(
        tr("Named user and group entries can be added or removed for this file. "
           "The full list, as reported by getfacl, is below. The base entry, the "
           "mask and other controls stay in the General tab's permissions."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *namedList = new QListWidget;
    Aero::setPointSize(namedList, 9);
    layout->addWidget(namedList);

    auto *buttons = new QHBoxLayout;
    auto *addButton = new QPushButton(tr("Add..."));
    auto *removeButton = new QPushButton(tr("Remove"));
    buttons->addWidget(addButton);
    buttons->addWidget(removeButton);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    m_securityText = new QPlainTextEdit;
    m_securityText->setReadOnly(true);
    m_securityText->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono = m_securityText->font();
    mono.setFamily(QStringLiteral("monospace"));
    Aero::setPointSize(m_securityText, 8);
    m_securityText->setFont(mono);
    layout->addWidget(m_securityText, 1);

    const bool local = m_item.isLocalFile();
    const bool haveTools = !QStandardPaths::findExecutable(QStringLiteral("getfacl")).isEmpty()
                        && !QStandardPaths::findExecutable(QStringLiteral("setfacl")).isEmpty();
    const QString path = m_item.localPath();
    auto *self = this;

    // getfacl on one local file answers at once; reading it synchronously
    // keeps the named list and the full text in step after every change.
    auto refresh = [this, namedList, addButton, removeButton, local, haveTools, path] {
        namedList->clear();
        if (!local) {
            m_securityText->setPlainText(tr("Access lists are available for local files only."));
        } else if (QStandardPaths::findExecutable(QStringLiteral("getfacl")).isEmpty()) {
            m_securityText->setPlainText(tr("getfacl is not installed."));
        } else {
            QProcess process;
            process.start(QStringLiteral("getfacl"), {path});
            process.waitForFinished(3000);
            const QString output = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
            m_securityText->setPlainText(output.isEmpty()
                ? tr("getfacl reported nothing for this file.")
                : output);
            for (const QString &line : output.split(QLatin1Char('\n'))) {
                // Entries look like user:alice:rwx (a tabbed comment may follow)
                const QString entry = line.section(QLatin1Char('\t'), 0, 0);
                const QStringList fields = entry.split(QLatin1Char(':'));
                if (fields.size() != 3 || fields.at(1).isEmpty()
                    || (fields.at(0) != QLatin1String("user") && fields.at(0) != QLatin1String("group")))
                    continue;
                auto *item = new QListWidgetItem;
                item->setText(tr("%1 %2: %3").arg(fields.at(0) == QLatin1String("user") ? tr("User") : tr("Group"),
                                                   fields.at(1), fields.at(2)));
                item->setData(Qt::UserRole, fields.at(0) + QLatin1Char(':') + fields.at(1));
                namedList->addItem(item);
            }
        }
        const bool editable = local && haveTools;
        addButton->setEnabled(editable);
        removeButton->setEnabled(editable && namedList->count() > 0);
    };

    auto runSetfacl = [this, self, path, refresh](const QStringList &arguments) {
        QProcess process;
        process.start(QStringLiteral("setfacl"), arguments + QStringList{path});
        process.waitForFinished(5000);
        const QString error = QString::fromUtf8(process.readAllStandardError()).trimmed();
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            MessageBoxes::showError(self, tr("Security"),
                tr("setfacl could not change the access list."), error);
            return;
        }
        refresh();
    };

    connect(addButton, &QPushButton::clicked, this, [this, runSetfacl] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Add access entry"));
        auto *form = new QFormLayout(&dialog);
        auto *type = new QComboBox(&dialog);
        type->addItem(tr("User"), QStringLiteral("u"));
        type->addItem(tr("Group"), QStringLiteral("g"));
        form->addRow(tr("Type"), type);
        auto *name = new QLineEdit(&dialog);
        name->setPlaceholderText(tr("User or group name"));
        form->addRow(tr("Name"), name);
        auto *perms = new QWidget(&dialog);
        auto *permRow = new QHBoxLayout(perms);
        permRow->setContentsMargins(0, 0, 0, 0);
        auto *read = new QCheckBox(tr("Read"), perms);
        auto *write = new QCheckBox(tr("Write"), perms);
        auto *exec = new QCheckBox(tr("Execute"), perms);
        permRow->addWidget(read);
        permRow->addWidget(write);
        permRow->addWidget(exec);
        permRow->addStretch(1);
        form->addRow(tr("Permissions"), perms);
        auto *buttonsBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttonsBox);
        connect(buttonsBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttonsBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        const QString who = name->text().trimmed();
        if (who.isEmpty() || who.contains(QLatin1Char(':')) || who.contains(QLatin1Char('/'))) {
            MessageBoxes::showError(this, tr("Security"), tr("Give a user or group name."));
            return;
        }
        const QString spec = type->currentData().toString() + QLatin1Char(':') + who + QLatin1Char(':')
            + (read->isChecked() ? QLatin1Char('r') : QLatin1Char('-'))
            + (write->isChecked() ? QLatin1Char('w') : QLatin1Char('-'))
            + (exec->isChecked() ? QLatin1Char('x') : QLatin1Char('-'));
        runSetfacl({QStringLiteral("-m"), spec});
    });

    connect(removeButton, &QPushButton::clicked, this, [this, namedList, runSetfacl] {
        const auto *item = namedList->currentItem();
        if (!item)
            return;
        const QStringList fields = item->data(Qt::UserRole).toString().split(QLatin1Char(':'));
        if (fields.size() != 2)
            return;
        const QString spec = (fields.at(0) == QLatin1String("user") ? QLatin1String("u") : QLatin1String("g"))
            + QLatin1Char(':') + fields.at(1);
        runSetfacl({QStringLiteral("-x"), spec});
    });
    connect(namedList, &QListWidget::currentRowChanged, this,
            [removeButton, namedList, local, haveTools](int row) {
        removeButton->setEnabled(local && haveTools && row >= 0);
    });

    refresh();
    return page;
}

QWidget *PropertiesDialog::buildPreviousVersionsTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(kTabMargin, 12, kTabMargin, kTabMargin);
    layout->setSpacing(10);

    auto *intro = Aero::label(
        tr("Earlier versions saved as snapper snapshots. "
           "Restoring replaces the current version with the snapshot's."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    m_versionsList = new QListWidget;
    Aero::setPointSize(m_versionsList, 9);
    m_versionsList->addItem(tr("Searching snapshots..."));
    layout->addWidget(m_versionsList, 1);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    m_restoreVersion = new QPushButton(tr("Restore..."));
    Aero::setPointSize(m_restoreVersion, 9);
    m_restoreVersion->setFixedSize(kButtonWidth, kButtonHeight);
    m_restoreVersion->setEnabled(false);
    buttons->addWidget(m_restoreVersion);
    layout->addLayout(buttons);

    connect(m_versionsList, &QListWidget::itemSelectionChanged, this, [this] {
        auto *selected = m_versionsList->currentItem();
        m_restoreVersion->setEnabled(selected && !selected->data(Qt::UserRole).toString().isEmpty());
    });

    connect(m_restoreVersion, &QPushButton::clicked, this, [this] {
        QListWidgetItem *selected = m_versionsList->currentItem();
        if (!selected)
            return;
        const QString snapshotPath = selected->data(Qt::UserRole).toString();
        if (snapshotPath.isEmpty())
            return;
        const QFileInfo saved(snapshotPath);
        if (!saved.exists() || saved.isSymLink() || saved.isDir() != m_item.isDir()) {
            QMessageBox::warning(this, tr("Restore Previous Version"),
                                 tr("This snapshot is unavailable or has a different file type."));
            return;
        }
        QUrl destination = m_item.url();
        KIO::JobFlags flags = KIO::DefaultFlags;
        if (saved.isDir()) {
            // Never merge an old tree into the live one or delete newer files.
            const QString folder = QFileDialog::getExistingDirectory(
                this, tr("Restore a copy into folder"), QFileInfo(m_item.localPath()).absolutePath());
            if (folder.isEmpty())
                return;
            const QString copy = QDir(folder).filePath(tr("%1 (restored)").arg(m_item.name()));
            if (QFileInfo::exists(copy)) {
                QMessageBox::warning(this, tr("Restore Previous Version"),
                                     tr("The restored folder already exists. Choose another location."));
                return;
            }
            destination = QUrl::fromLocalFile(copy);
        } else {
            if (QMessageBox::question(this, tr("Restore Previous Version"),
                    tr("Replace the current version of %1 with the snapshot in\n%2?")
                        .arg(m_item.name(), snapshotPath),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            flags = KIO::Overwrite;
        }
        m_restoreVersion->setEnabled(false);
        KIO::CopyJob *job = KIO::copyAs(QUrl::fromLocalFile(snapshotPath), destination, flags);
        connect(job, &KJob::result, this, [this, job] {
            m_restoreVersion->setEnabled(m_versionsList->currentItem() != nullptr);
            if (job->error()) {
                MessageBoxes::showError(
                    this, tr("Restore Previous Version"),
                    tr("Cannot restore %1.").arg(m_item.name()),
                    job->errorString());
            } else {
                m_item.refresh();
                MessageBoxes::showInformation(
                    this, tr("Restore Previous Version"),
                    tr("%1 has been restored.").arg(m_item.name()));
            }
        });
    });

    if (!m_item.isLocalFile()) {
        m_versionsList->clear();
        m_versionsList->addItem(tr("Snapshots are available for local files only."));
        return page;
    }

    const QString path = m_item.localPath();
    // Unparented for the same reason as the Details tab's watcher: the
    // dialog may be gone by the time the snapshot scan answers.
    auto *watcher = new QFutureWatcher<QStringList>;
    const QPointer<PropertiesDialog> self(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, watcher,
            [watcher, self, this] {
        // this is only touched under the guard, while the dialog lives
        if (!self) {
            watcher->deleteLater();
            return;
        }
        const QStringList rows = watcher->result();
        watcher->deleteLater();
        m_versionsList->clear();
        if (rows.isEmpty()) {
            m_versionsList->addItem(
                tr("No snapper snapshots of this item were found."));
            return;
        }
        for (const QString &entry : rows) {
            const QStringList parts = entry.split(QLatin1Char('\t'));
            if (parts.size() != 2) {
                m_versionsList->addItem(entry);
                continue;
            }
            auto *item = new QListWidgetItem(parts.first(), m_versionsList);
            item->setData(Qt::UserRole, parts.last());
        }
    });
    watcher->setFuture(QtConcurrent::run([path] { return snapshotVersionRows(path); }));
    return page;
}

QWidget *PropertiesDialog::buildHeader()
{
    auto *header = new QWidget;
    auto *layout = new QHBoxLayout(header);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kColumnGap);

    auto *icon = new QLabel;
    icon->setPixmap(windowIcon().pixmap(32, 32));
    // As wide as the label column, so the name box lines up with the values
    icon->setFixedSize(kLabelColumnWidth, 32);
    icon->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->addWidget(icon);

    m_name = new QLineEdit(m_item.name());
    m_name->setToolTip(tr("F2 to edit the name. Ctrl+Shift+C to copy the full path."));
    Aero::setPointSize(m_name, 9);
    // Renaming needs the folder the item is in to be writable
    const QString folder = QFileInfo(m_item.localPath()).absolutePath();
    m_name->setReadOnly(!QFileInfo(folder).isWritable());
    layout->addWidget(m_name, 1);

    return header;
}

QWidget *PropertiesDialog::buildOpensWith()
{
    auto *opensWith = new QWidget;
    auto *layout = new QHBoxLayout(opensWith);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    m_opensWithIcon = new QLabel;
    m_opensWithIcon->setFixedSize(16, 16);
    layout->addWidget(m_opensWithIcon);

    m_opensWithName = Aero::label(QString());
    layout->addWidget(m_opensWithName, 1);

    auto *change = new QPushButton(tr("&Change..."));
    Aero::setPointSize(change, 9);
    change->setFixedSize(kButtonWidth, kButtonHeight);
    connect(change, &QPushButton::clicked,
            this, &PropertiesDialog::changeOpensWith);
    layout->addWidget(change);

    const KService::Ptr current =
        KApplicationTrader::preferredService(m_item.mimetype());
    showOpensWith(current);
    return opensWith;
}

void PropertiesDialog::showOpensWith(const KService::Ptr &service)
{
    if (!service) {
        m_opensWithName->setText(tr("Unknown application"));
    } else {
        m_opensWithName->setText(service->name());
        m_opensWithIcon->setPixmap(QIcon::fromTheme(service->icon()).pixmap(16, 16));
    }
}

void PropertiesDialog::changeOpensWith()
{
    const QString mimeType = m_item.mimetype();

    // KDE's chooser for now, which a Win7 one could replace later on
    KOpenWithDialog chooser(mimeType, QString(), this);
    // A command typed in rather than picked from the list gets a launcher
    // made for it, since only a launcher can be remembered as the default
    chooser.setSaveNewApplications(true);
    if (chooser.exec() != QDialog::Accepted)
        return;

    const KService::Ptr service = chooser.service();
    if (!service)
        return;

    KApplicationTrader::setPreferredService(mimeType, service);
    showOpensWith(service);
}

QLabel *PropertiesDialog::addRow(QGridLayout *grid, int &row,
                                 const QString &key, const QString &value)
{
    QLabel *keyLabel = Aero::label(key);
    QLabel *valueText = valueLabel(value);
    if (grid == m_detailsGrid)
        valueText->setWordWrap(true);
    grid->addWidget(keyLabel, row, 0, Qt::AlignLeft | Qt::AlignTop);
    grid->addWidget(valueText, row, 1, Qt::AlignTop);
    ++row;
    return valueText;
}

void PropertiesDialog::addSeparator(QGridLayout *grid, int &row)
{
    grid->addWidget(Aero::hairline(kSeparatorColor), row, 0, 1, 2);
    ++row;
}

void PropertiesDialog::startCounting()
{
    // A KIO job walks the folder on another thread and keeps running totals,
    // which the timer reads so the numbers climb as Win7's do
    m_sizeJob = KIO::directorySize(m_item.url());

    m_countTimer = new QTimer(this);
    m_countTimer->setInterval(kCountInterval);
    connect(m_countTimer, &QTimer::timeout, this, &PropertiesDialog::showCount);

    // The job deletes itself after this, so the final totals are read here
    connect(m_sizeJob, &KJob::result, this, [this] {
        m_countTimer->stop();
        showCount();
    });

    showCount();
    m_countTimer->start();
}

void PropertiesDialog::showCount()
{
    if (!m_sizeJob)
        return;

    m_sizeValue->setText(sizeText(m_sizeJob->totalSize()));

    // Only local folders can say how much space they take up
    const std::optional<KIO::filesize_t> onDisk = m_sizeJob->totalSizeOnDisk();
    if (onDisk)
        m_sizeOnDiskValue->setText(sizeText(*onDisk));
    else
        m_sizeOnDiskValue->setText(tr("Unknown"));

    const QLocale locale = QLocale::system();
    const QString files = locale.toString(qulonglong(m_sizeJob->totalFiles()));
    const QString folders = locale.toString(qulonglong(m_sizeJob->totalSubdirs()));
    m_containsValue->setText(tr("%1 Files, %2 Folders").arg(files, folders));
}

void PropertiesDialog::applyChanges(bool closeWhenDone)
{
    const QString renameTitle = tr("Error Renaming File or Folder");

    // Checked before anything is changed, so a bad name leaves read-only as
    // it was too
    QString newName = m_name->text();
    // Apply a changed Hidden attribute exactly once, including when the
    // user already edited the leading dot by hand. Validate the final name.
    const bool wantHidden = m_hidden->isChecked();
    if (wantHidden != m_item.isHidden() && !newName.isEmpty()) {
        if (wantHidden && !newName.startsWith(QLatin1Char('.')))
            newName.prepend(QLatin1Char('.'));
        else if (!wantHidden && newName.startsWith(QLatin1Char('.')))
            newName.remove(0, 1);
    }
    if (newName.isEmpty()) {
        MessageBoxes::showError(this, renameTitle,
                                tr("You must type a file name."));
        return;
    }
    const bool isDotName = newName == QLatin1String(".")
        || newName == QLatin1String("..");
    if (newName.contains(QLatin1Char('/')) || isDotName) {
        MessageBoxes::showError(this, renameTitle,
                                tr("A file name cannot contain a / or be "
                                   "just dots."));
        return;
    }

    // The Customize tab's settings belong to the folder itself, before any
    // rename below moves it
    if (!applyCustomize())
        return;

    // Read-only first, while the item is still under its old name
    const bool wantReadOnly = m_readOnly->isChecked();
    const bool isReadOnly = !m_item.isWritable();
    if (wantReadOnly != isReadOnly) {
        // Read-only takes write away from everyone, and clearing it gives
        // the owner write back, leaving whatever the group and others had
        mode_t mode = m_item.permissions();
        if (wantReadOnly)
            mode &= ~(S_IWUSR | S_IWGRP | S_IWOTH);
        else
            mode |= S_IWUSR;

        const QByteArray encoded = QFile::encodeName(m_item.localPath());
        if (::chmod(encoded.constData(), mode) != 0) {
            MessageBoxes::showError(
                this, tr("Error Applying Attributes"),
                tr("Cannot change the attributes of %1.").arg(m_item.name()),
                qt_error_string(errno));
            return;
        }
        m_item.refresh();
    }

    if (newName == m_item.name()) {
        finishApplying(closeWhenDone);
        return;
    }

    QUrl target = m_item.url().adjusted(QUrl::RemoveFilename);
    target.setPath(target.path() + newName);

    // Win7 refuses rather than offering to overwrite, which KIO's own
    // prompt would do if the job were left to find out
    if (QFileInfo::exists(target.toLocalFile())) {
        MessageBoxes::showError(this, renameTitle,
                                tr("There is already a file with the same "
                                   "name in this location."));
        return;
    }

    KIO::CopyJob *job = KIO::moveAs(m_item.url(), target, KIO::HideProgressInfo);
    KIO::FileUndoManager::self()->recordCopyJob(job);
    setBusy(true);

    connect(job, &KJob::result, this,
            [this, target, newName, closeWhenDone, renameTitle](KJob *finished) {
        setBusy(false);

        if (finished->error()) {
            MessageBoxes::showError(
                this, renameTitle,
                tr("Cannot rename %1.").arg(m_item.name()),
                finished->errorString());
            return;
        }

        // The item now lives under its new name, so a second Apply starts
        // from there rather than renaming a file that is gone
        m_item.setUrl(target);
        m_item.setName(newName);
        m_item.refresh();
        m_name->setText(newName);
        m_hidden->setChecked(m_item.isHidden());
        setWindowTitle(tr("%1 Properties").arg(newName));

        finishApplying(closeWhenDone);
    });
}

void PropertiesDialog::finishApplying(bool closeWhenDone)
{
    if (closeWhenDone) {
        accept();
        return;
    }

    // Everything on screen is now what is on disk
    m_apply->setEnabled(false);
}

void PropertiesDialog::setBusy(bool busy)
{
    m_ok->setEnabled(!busy);
    m_apply->setEnabled(!busy);
}
