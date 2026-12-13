#include "MainWindow.h"
#include "RemoteFiles.h"
#include "FolderIcons.h"
#include "MessageBoxes.h"
#include "Assets.h"
#include "AccessDialogs.h"
#include "AddressPath.h"
#include "Branding.h"
#include "ComputerModel.h"
#include "ComputerView.h"
#include "CollectionView.h"
#include "ui/control/ControlPanelView.h"
#include "ui/control/PageRegistry.h"
#include "MenuEntries.h"
#include "DetailsPane.h"
#include "DirectoryModel.h"
#include "DiskUsageDialog.h"
#include "DriveLabel.h"
#include "AboutDialog.h"
#include "Archives.h"
#include "FileOps.h"
#include "FileView.h"
#include "aero/icons.h"
#include "Locations.h"
#include "MapDriveDialog.h"
#include "MountDialog.h"
#include "OptionsDialog.h"
#include "NavigationPane.h"
#include "PreviewPane.h"
#include "Settings.h"
#include "FrequentFolders.h"
#include "SessionStore.h"
#include "TabStrip.h"
#include "TransferTargets.h"
#include "Win7Format.h"
#include "aero/arrows.h"
#include "aero/buttons.h"
#include "aero/strips.h"
#include "aero/text.h"
#include "aero/artwork.h"

#include <KDirModel>
#include <KConfigGroup>
#include <KFileItemActions>
#include <KFileItemListProperties>
#include <KFilePlacesModel>
#include <KIO/FileSystemFreeSpaceJob>
#include <KIO/FileUndoManager>
#include <KIO/Global>
#include <kio_version.h>
#include <KNewFileMenu>
#include <KProtocolInfo>
#include <KUrlMimeData>
#include <KWindowSystem>
#include <KMessageWidget>
#include <KSharedConfig>

#include <AeroQt/insetwindow.h>
#include <AeroQt/navbuttons.h>

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCompleter>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <optional>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QDataStream>
#include <QDir>
#include <QDrag>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QKeySequence>
#include <QAudioDevice>
#include <QAudioInput>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMediaRecorder>
#include <QTemporaryDir>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QProcess>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegularExpression>
#include <QResource>
#include <QResizeEvent>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStringListModel>
#include <QStatusBar>
#include <QStyle>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>

namespace {

// The gap Win7 leaves between the navigation pane and the file list
constexpr int kListLeftMargin = 8;

constexpr int kMinSearchBoxWidth = 160;
constexpr int kMaxSearchBoxWidth = 300;

// Long enough that ordinary local folders never show the placeholder at all
constexpr int kLoadingPlaceholderDelay = 400;

// The address bar's fill runs on a timer rather than on the listing, most
// directories reporting no progress at all and the rest reporting it late, so
// it creeps to a ceiling, waits there, then runs out once the folder lands
constexpr int kProgressCeiling = 80;
constexpr int kProgressTickInterval = 200;
constexpr int kProgressTickStep = 1;          // so the ceiling is sixteen seconds off

// Two pixels is the glass texture's own frame
constexpr int kPathProgressInset = 2;

// Faded rather than solid, the crumbs having to stay readable across it
constexpr qreal kPathProgressOpacity = 0.5;

constexpr int kProgressFinishDuration = 180;

constexpr int kNotificationDelay = 1000;
constexpr int kNotificationSlideDuration = 180;

// Or a directory with thousands of subfolders builds a menu off the screen
constexpr int kMaxCrumbMenuEntries = 60;

constexpr int kMaxRecentEntries = 15;

// How many closed tabs Ctrl+Shift+T can bring back
constexpr int kMaxClosedTabs = 25;

// How long the window has to stay on a folder for it to count as used
constexpr int kDwellMs = 3000;

// How long after a drag lets a window go the pointer is looked for over it
constexpr int kDropMeasureMs = 2000;

// A measured decoration larger than this is some other movement, not a frame
constexpr int kMaxFrameSide = 40;
constexpr int kMaxFrameTop = 80;

bool useIntegratedCaption()
{
    const KConfigGroup decoration(KSharedConfig::openConfig(QStringLiteral("kwinrc")),
                                  QStringLiteral("org.kde.kdecoration2"));
    if (decoration.readEntry("library", QString()) != QLatin1String("org.smod.smod"))
        return false;

    const auto config = KSharedConfig::openConfig(QStringLiteral("smodrc"));
    for (int index = 0; ; ++index) {
        const QString name = QStringLiteral("Windeco Exception %1").arg(index);
        if (!config->hasGroup(name))
            break;
        const KConfigGroup exception(config, name);
        if (!exception.readEntry("Enabled", true)
            || exception.readEntry("ExceptionType", 0) != 0)
            continue;
        const QRegularExpression pattern(exception.readEntry("ExceptionPattern", QString()));
        if (!pattern.pattern().isEmpty() && pattern.match(QStringLiteral("explorer")).hasMatch())
            return exception.readEntry("HideTitleBar", false);
    }
    return false;
}

// The item a crumb's Alt gesture reports on, where the crumb's own location
// is not itself a file item: an elevated folder reports as the plain folder,
// a place inside an archive as the archive file, search results as the
// folder that was searched. Null where there is nothing to report on.
std::optional<KFileItem> propertiesItemFor(const QUrl &url)
{
    if (!url.isValid() || Locations::isComputer(url) || Locations::isCollection(url)
        || Locations::isControlPanel(url) || url.scheme() == QLatin1String("trash"))
        return std::nullopt;
    if (url.scheme() == QLatin1String("admin")) {
        QUrl local = url;
        local.setScheme(QStringLiteral("file"));
        return KFileItem(local);
    }
    if (Locations::isSearch(url)) {
        const QUrl folder = Locations::searchFolder(url);
        if (folder.isLocalFile())
            return KFileItem(folder);
        return std::nullopt;
    }
    if (Archives::isInsideArchive(url)) {
        const QUrl archive = Archives::archiveFileFor(url);
        if (archive.isValid())
            return KFileItem(archive);
        return std::nullopt;
    }
    return KFileItem(url);
}

class CaptionButton : public QAbstractButton {
public:
    CaptionButton(const QString &name, const QString &label, QWidget *parent)
        : QAbstractButton(parent), m_name(name)
    {
        setAccessibleName(label);
        setToolTip(label);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(name == QLatin1String("close") ? 49 : name == QLatin1String("maximize") ? 27 : 29, 20);
        setMouseTracking(true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const QString active = window()->isActiveWindow() ? QStringLiteral("focused") : QStringLiteral("unfocused");
        const QString state = isDown() ? QStringLiteral("active")
                              : underMouse() ? QStringLiteral("hover") : QStringLiteral("normal");
        const QString base = QStringLiteral(":/decoration/");
        const QPixmap background(base + QStringLiteral("button/") + active + QLatin1Char('/')
                                 + m_name + QLatin1Char('/') + state);
        if (background.isNull()) {
            QStyle::StandardPixmap fallback = QStyle::SP_TitleBarMinButton;
            if (m_name == QLatin1String("maximize"))
                fallback = window()->isMaximized() ? QStyle::SP_TitleBarNormalButton : QStyle::SP_TitleBarMaxButton;
            else if (m_name == QLatin1String("close"))
                fallback = QStyle::SP_TitleBarCloseButton;
            style()->standardIcon(fallback).paint(&painter, rect());
            return;
        }
        painter.drawPixmap(rect(), background);
        QString glyphName = m_name;
        if (m_name == QLatin1String("maximize") && window()->isMaximized())
            glyphName = QStringLiteral("restore");
        const QPixmap glyph(base + QStringLiteral("glyphs/") + glyphName + QLatin1Char('/') + state);
        const QSize size = glyph.deviceIndependentSize().toSize();
        painter.drawPixmap(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), glyph);
    }

    void enterEvent(QEnterEvent *event) override { QAbstractButton::enterEvent(event); update(); }
    void leaveEvent(QEvent *event) override { QAbstractButton::leaveEvent(event); update(); }

private:
    QString m_name;
};

Aero::MenuButton *commandButton(QAction *action, Qt::ToolButtonStyle style)
{
    auto *button = new Aero::MenuButton(action->text());
    button->setDefaultAction(action);
    button->setAccessibleName(action->text());
    button->setToolButtonStyle(style);
    button->setShowArrow(false);
    return button;
}

void clearHeaderMenu(QMenu &menu)
{
    // QMenu::clear removes submenu entries but leaves the child QMenus alive.
    qDeleteAll(menu.findChildren<QMenu *>(QString(), Qt::FindDirectChildrenOnly));
    menu.clear();
}

// In creation order, and owning nothing, windows deleting themselves on close
QList<MainWindow *> g_windows;

// The window that had the focus last, and since when Explorer has had none
QPointer<MainWindow> g_lastFocused;
QElapsedTimer g_focusLeft;

// How long after Explorer lost the focus its last window still counts as the
// one the user is in: a launcher's own window takes the focus as it opens
constexpr int kRecentFocusMs = 1500;

// So a selection of thousands does not flood the answer
constexpr int kMaxReportedSelection = 200;

// The browser window a window of Explorer's belongs to: itself, or the one a
// dialog was raised over
MainWindow *mainWindowFor(QWindow *window)
{
    if (!window)
        return nullptr;
    const QWidgetList tops = QApplication::topLevelWidgets();
    for (QWidget *top : tops) {
        if (top->windowHandle() != window)
            continue;
        for (QWidget *widget = top; widget; widget = widget->parentWidget()) {
            if (auto *main = qobject_cast<MainWindow *>(widget))
                return main;
        }
        return nullptr;
    }
    return nullptr;
}

void trackFocus()
{
    static bool tracking = false;
    if (tracking)
        return;
    tracking = true;
    QObject::connect(qApp, &QGuiApplication::focusWindowChanged, qApp, [](QWindow *focus) {
        if (!focus) {
            g_focusLeft.start();
            return;
        }
        g_focusLeft.invalidate();
        g_lastFocused = mainWindowFor(focus);
    });
}

// Where a window may go in the current mode: with the Control Panel alone every
// location is its home page, and with it turned off its pages are Computer
QUrl locationForMode(const QUrl &url)
{
    const Settings::AppMode mode = Settings::appMode();
    const bool controlPanel = Locations::isControlPanel(url);

    if (mode == Settings::AppMode::ControlPanelOnly && !controlPanel)
        return Locations::controlPanel();
    if (mode == Settings::AppMode::ExplorerOnly && controlPanel)
        return Locations::computer();
    return url;
}

const QString &wslPathTool()
{
    static const QString tool = QStandardPaths::findExecutable(QStringLiteral("wslpath"));
    return tool;
}

// WSL knows the configured mount points and the current distribution's UNC
// name. Only run it on explicit address or clipboard commands, off the UI path.
void convertWslPath(QWidget *window, const QString &mode, const QString &path,
                    const std::function<void(const QString &)> &done)
{
    auto *process = new QProcess(window);
    QObject::connect(process, &QProcess::errorOccurred, window, [process, done](auto error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
            done({});
        }
    });
    QObject::connect(process, &QProcess::finished, window,
                     [process, done](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        QString result;
        if (code == 0 && status == QProcess::NormalExit)
            result = QString::fromUtf8(process->readAllStandardOutput());
        if (result.endsWith(QLatin1Char('\n')))
            result.chop(1);
        done(result);
    });
    QTimer::singleShot(5000, process, &QProcess::kill);
    process->start(wslPathTool(), {mode, path});
}

// Win7's address bar takes "Control Panel" typed as if it were a path, with
// the page after it, so this gives the location for that text and an invalid
// one for anything else, which is then read as an ordinary path
QUrl controlPanelFromTyped(const QString &text)
{
    const QString name = QStringLiteral("Control Panel");
    if (!text.startsWith(name, Qt::CaseInsensitive))
        return {};

    QString page = text.mid(name.length());
    page.replace(QLatin1Char('\\'), QLatin1Char('/'));

    // "Control Panels" is a name of its own rather than a page under it
    if (!page.isEmpty() && !page.startsWith(QLatin1Char('/')))
        return {};

    while (page.startsWith(QLatin1Char('/')))
        page.remove(0, 1);
    while (page.endsWith(QLatin1Char('/')))
        page.chop(1);
    return Locations::controlPanel(ControlPanel::View::resolvePath(page));
}

} // namespace

int MainWindow::openWindowCount()
{
    return g_windows.size();
}

QVariantMap MainWindow::activeFolder()
{
    MainWindow *window = mainWindowFor(QGuiApplication::focusWindow());
    if (!window && !QGuiApplication::focusWindow() && g_lastFocused && g_focusLeft.isValid()
        && g_focusLeft.elapsed() < kRecentFocusMs)
        window = g_lastFocused;

    QVariantMap answer;
    // A folder's URL ends with a slash, which its items' paths would not match
    const QUrl url = window ? window->currentUrl().adjusted(QUrl::StripTrailingSlash) : QUrl();
    if (!url.isLocalFile())
        return answer;
    answer.insert(QStringLiteral("folder"), url.toLocalFile());

    QStringList selected;
    const QList<QUrl> urls = window->selectedUrls();
    for (const QUrl &item : urls) {
        if (selected.size() == kMaxReportedSelection)
            break;
        if (item.isLocalFile())
            selected.append(item.toLocalFile());
    }
    answer.insert(QStringLiteral("selected"), selected);
    return answer;
}

MainWindow *MainWindow::openWindow(const QUrl &folder, const QList<QUrl> &selection,
                                   const QString &startupId)
{
    QUrl target = folder;
    if (!target.isValid()) {
        // A plain launch, which with the Control Panel alone opens it directly
        // rather than being redirected there with a notice
        target = startLocation();
    }

    // Decided here rather than left to the new window, so a window already on
    // the allowed location is the one reused
    const QUrl allowed = locationForMode(target);
    const bool redirected = !allowed.matches(target, QUrl::StripTrailingSlash);
    target = allowed;

    // Two reveal requests for the same folder should end up as one window with
    // both files showing, and a tab already on the folder is brought forward
    MainWindow *window = nullptr;
    for (MainWindow *candidate : std::as_const(g_windows)) {
        const int tab = candidate->tabShowing(target);
        if (tab >= 0) {
            window = candidate;
            candidate->switchToTab(tab);
            break;
        }
    }
    if (!window && Settings::externalFoldersInTabs() && !g_windows.isEmpty()) {
        window = g_lastFocused ? g_lastFocused.data() : g_windows.last();
        window->openInNewTab(target, true);
    }
    if (!window) {
        window = new MainWindow(target);
        window->show();
    }

    if (!selection.isEmpty()) {
        // A reveal can reuse a tab whose live filter hides the requested file.
        if (window->currentUrl().isLocalFile() && !window->m_searchBox->text().isEmpty()
            && std::any_of(selection.cbegin(), selection.cend(), [window](const QUrl &url) {
                return !window->m_model->indexForUrl(url).isValid();
            })) {
            window->m_searchBox->clear();
            window->m_pendingScroll = -1;
        }
        window->selectOnArrival(selection);
    }

    if (redirected)
        window->showModeNotice();

    // Without the caller's token the window is stacked on top but left
    // unfocused, covering what the user was doing and still refusing their keys
    if (!startupId.isEmpty())
        KWindowSystem::setCurrentXdgActivationToken(startupId);
    window->show();
    window->raise();
    if (QWindow *handle = window->windowHandle())
        KWindowSystem::activateWindow(handle);

    return window;
}

int MainWindow::restoreSession()
{
    const QJsonArray windows = SessionStore::instance()->takeLastSession();
    int opened = 0;
    for (const QJsonValue &value : windows) {
        const QJsonObject entry = value.toObject();
        const QJsonArray tabs = entry.value(QStringLiteral("tabs")).toArray();
        int current = entry.value(QStringLiteral("current")).toInt();

        // A folder deleted or unmounted since is left out
        QList<QUrl> urls;
        for (int i = 0; i < tabs.size(); ++i) {
            const QUrl url(tabs.at(i).toString(), QUrl::StrictMode);
            const bool gone = !url.isValid()
                || (url.isLocalFile() && !QFileInfo(url.toLocalFile()).isDir());
            if (gone) {
                if (i < current)
                    --current;
                continue;
            }
            urls.append(locationForMode(url));
        }
        if (urls.isEmpty())
            continue;
        current = qBound(0, current, int(urls.size()) - 1);

        auto *window = new MainWindow(urls.at(current));
        const QByteArray geometry =
            QByteArray::fromBase64(entry.value(QStringLiteral("geometry")).toString().toLatin1());
        if (!geometry.isEmpty())
            window->restoreGeometry(geometry);
        for (int i = 0; i < urls.size(); ++i) {
            if (i == current)
                continue;
            TabState state;
            state.history = {urls.at(i)};
            state.historyIndex = 0;
            window->insertTab(i, state, false);
        }
        window->show();
        ++opened;
    }
    return opened;
}

QJsonArray MainWindow::sessionSnapshot()
{
    QJsonArray windows;
    for (const MainWindow *window : std::as_const(g_windows)) {
        // A window closing is hidden first and only deleted later
        if (window->isVisible())
            windows.append(window->sessionEntry());
    }
    return windows;
}

QJsonObject MainWindow::sessionEntry() const
{
    QJsonArray tabs;
    int current = 0;
    for (int i = 0; i < m_tabs.size(); ++i) {
        QUrl url = tabUrl(i);
        // Search results come back as the folder searched, the search being
        // over, and an elevated view as the plain folder, never asking for a
        // password at logon
        if (Locations::isSearch(url))
            url = Locations::searchFolder(url);
        if (url.scheme() == QLatin1String("admin"))
            url.setScheme(QStringLiteral("file"));
        if (!url.isValid())
            continue;
        if (i == m_currentTab)
            current = int(tabs.size());
        tabs.append(url.toString(QUrl::FullyEncoded));
    }
    QJsonObject entry;
    entry.insert(QStringLiteral("tabs"), tabs);
    entry.insert(QStringLiteral("current"), current);
    entry.insert(QStringLiteral("geometry"), QString::fromLatin1(saveGeometry().toBase64()));
    return entry;
}

MainWindow::Crumb MainWindow::driveFor(const QString &path) const
{
    KFilePlacesModel *places = m_places->placesModel();
    QString label;
    QUrl mountUrl;
    int bestLength = -1;

    for (int row = 0; row < places->rowCount(); ++row) {
        const QModelIndex index = places->index(row, 0);
        const KFilePlacesModel::GroupType group = places->groupType(index);
        if (group != KFilePlacesModel::DevicesType
            && group != KFilePlacesModel::RemovableDevicesType) {
            continue;
        }

        const QUrl deviceUrl = places->url(index);
        if (!deviceUrl.isLocalFile())
            continue;

        // Only a mount the path is on, so /media/a must not claim /media/ab
        const QString mount = QDir::cleanPath(deviceUrl.toLocalFile());
        const bool isRoot = (mount == QLatin1String("/"));
        QString mountPrefix = mount;
        if (!isRoot)
            mountPrefix += QLatin1Char('/');
        if (path != mount && !path.startsWith(mountPrefix))
            continue;

        // The longest match wins, the nearer mount being the one it is on
        if (mount.length() > bestLength) {
            bestLength = mount.length();
            // Never substituted, friendly mode renaming directories and not
            // drives
            label = DriveLabel::forPlace(places, index);
            mountUrl = deviceUrl;
        }
    }

    if (bestLength < 0) {
        // Nothing in the places model claims this path, which happens before
        // the model has finished populating
        return {tr("Local Disk"), QUrl::fromLocalFile(QStringLiteral("/"))};
    }
    return {label, mountUrl};
}

QList<MainWindow::Crumb> MainWindow::crumbsFor(const QUrl &url) const
{
    QList<Crumb> crumbs;

    if (Locations::isCollection(url))
        return {{url == Locations::home() ? tr("Home") : tr("Gallery"), url}};

    // Win7's Control Panel trail starts at the Control Panel itself rather
    // than at Computer, and each page is a crumb the way a folder is
    if (Locations::isControlPanel(url)) {
        crumbs.append({tr("Control Panel"), Locations::controlPanel()});

        const QStringList segments = Locations::controlPanelPage(url).split(
            QLatin1Char('/'), Qt::SkipEmptyParts);
        QString walk;
        for (const QString &segment : segments) {
            if (!walk.isEmpty())
                walk += QLatin1Char('/');
            walk += segment;
            crumbs.append({ControlPanel::View::displayName(segment),
                           Locations::controlPanel(walk)});
        }
        return crumbs;
    }

    crumbs.append({tr("Computer"), Locations::computer()});

    if (Locations::isComputer(url))
        return crumbs;

    // Search results hang off the folder that was searched
    if (Locations::isSearch(url)) {
        const QUrl folder = Locations::searchFolder(url);
        crumbs = crumbsFor(folder);
        QString where;
        if (!crumbs.isEmpty())
            where = crumbs.last().label;
        crumbs.append({tr("Search Results in %1").arg(where), url});
        return crumbs;
    }

    // An archive is browsed at the path of the archive file itself, so the
    // trail runs through the real folders and carries on into it
    if (Archives::isInsideArchive(url)) {
        const QUrl archiveFile = Archives::archiveFileFor(url);
        if (archiveFile.isValid()) {
            crumbs = crumbsFor(KIO::upUrl(archiveFile));
            QUrl walk = archiveFile;
            walk.setScheme(url.scheme());
            crumbs.append({archiveFile.fileName(), walk});

            // Whatever is left is the path inside the archive
            const QString inside = url.path().mid(archiveFile.path().length());
            const QStringList segments =
                inside.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            for (const QString &segment : segments) {
                walk.setPath(walk.path() + QLatin1Char('/') + segment);
                crumbs.append({segment, walk});
            }
            return crumbs;
        }
    }

    // An elevated view is an ordinary path served by a different worker, so it
    // gets the ordinary trail, and the targets stay elevated since a crumb
    // dropping back would take the window's privileges away halfway along
    if (url.scheme() == QLatin1String("admin")) {
        QUrl local = url;
        local.setScheme(QStringLiteral("file"));
        crumbs = crumbsFor(local);
        for (Crumb &crumb : crumbs) {
            if (crumb.target.isLocalFile())
                crumb.target.setScheme(QStringLiteral("admin"));
        }
        return crumbs;
    }

    if (!url.isLocalFile()) {
        // Remote and virtual locations hang straight off Computer
        QString label = url.scheme();
        if (url.scheme() == QLatin1String("trash"))
            label = tr("Recycle Bin");
        crumbs.append({label, url});
        return crumbs;
    }

    const QString path = QDir::cleanPath(url.toLocalFile());

    // Computer, then a drive, then folders, and home is walked through like
    // any other path rather than collapsed to a root of its own
    const Crumb drive = driveFor(path);
    crumbs.append(drive);

    // The rest of the path below the mount point, one folder at a time
    const QString mount = QDir::cleanPath(drive.target.toLocalFile());
    const bool mountIsRoot = (mount == QLatin1String("/"));
    QString walk;
    QString belowMount = path;
    if (!mountIsRoot) {
        walk = mount;
        belowMount = path.mid(mount.length());
    }

    const QStringList segments = belowMount.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &segment : segments) {
        walk += QLatin1Char('/') + segment;
        // The label may be rewritten for friendly naming, the target never
        QString label = Branding::folderName(walk);
        if (label.isEmpty())
            label = segment;
        crumbs.append({label, QUrl::fromLocalFile(walk)});
    }
    return crumbs;
}

QSoundEffect *MainWindow::navSound()
{
    if (!m_navSound) {
        m_navSound = new QSoundEffect(this);
        m_navSound->setSource(QUrl::fromLocalFile(
            "/usr/share/sounds/Windows 7/og/Windows Navigation Start.wav"));
        m_navSound->setVolume(1.0f);
    }
    return m_navSound;
}

MainWindow::MainWindow(const QUrl &startUrl, QWidget *parent)
    : QMainWindow(parent)
    , m_model(new DirectoryModel(this))
    , m_places(new NavigationPane(this))
{
    // From the navigation pane's places model, so the two agree about which
    // drives exist
    m_computerModel = new ComputerModel(m_places->placesModel(), this);

    g_windows.append(this);
    trackFocus();

    setAttribute(Qt::WA_DeleteOnClose);
    setMinimumSize(700, 460);
    resize(940, 620);

    auto *central = new QWidget;
    // ID scoped, a declaration only sheet matching everything and dragging
    // every descendant, scroll bars included, into the stylesheet engine
    central->setObjectName("explorerCentral");
    central->setStyleSheet(Aero::panelSheet(central->objectName(), Aero::Palette::Surface));

    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Before the actions and the command bar, which both refer to the file view
    QWidget *body = buildBody();
    buildActions();
    buildNavigationBar();

    m_commandBar = buildCommandBar();
    m_commandBar->installEventFilter(this);
    root->addWidget(m_commandBar);
    root->addWidget(buildSearchAgainBar());
    root->addWidget(buildNotificationBar());
    root->addWidget(body, 1);

    m_details = new DetailsPane;
    root->addWidget(m_details);

    setCentralWidget(central);
    // The Win7 status bar, off unless Folder Options asks for it: one label
    // the counts below fill in.
    m_statusLabel = new QLabel(this);
    statusBar()->addWidget(m_statusLabel);
    statusBar()->setVisible(Settings::showStatusBar());

    // The Layout menu and Folder Options control the classic menu bar.
    buildMenuBar();
    menuBar()->setVisible(Settings::alwaysShowMenus());

    // After the central widget is set, and the bar must not also be in that
    // layout, the inset call placing it in the frame's glass area itself
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    Aero::makeInsetWindow(this, central, m_navBar, nullptr);

    m_navigationJoin = new QWidget(this);
    m_navigationJoin->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_navigationJoin->setStyleSheet(QStringLiteral("background: #e3edf7;"));
    m_navigationJoin->hide();
    m_navBar->installEventFilter(this);

    connect(m_tabStrip, &TabStrip::tabClicked, this, &MainWindow::switchToTab);
    connect(m_tabStrip, &TabStrip::closeRequested, this, &MainWindow::closeTab);
    connect(m_tabStrip, &TabStrip::newTabRequested, this, &MainWindow::newTab);
    connect(m_tabStrip, &TabStrip::contextMenuRequested,
            this, &MainWindow::showTabContextMenu);
    connect(m_tabStrip, &TabStrip::tabMoved, this, [this](int from, int to) {
        // The strip has already moved its own entry and selected the tab
        m_tabs.move(from, to);
        if (m_currentTab == from)
            m_currentTab = to;
        else if (from < m_currentTab && to >= m_currentTab)
            --m_currentTab;
        else if (from > m_currentTab && to <= m_currentTab)
            ++m_currentTab;
        SessionStore::instance()->windowsChanged();
    });
    connect(m_tabStrip, &TabStrip::tearOffRequested, this, &MainWindow::tearOffTab);
    connect(m_tabStrip, &TabStrip::windowDragRequested, this, [this](const QPoint &pressPos) {
        followPointer(m_tabStrip, m_tabStrip->mapTo(this, pressPos));
    });
    connect(m_tabStrip, &TabStrip::tabWindowDropped, this, [this](QDropEvent *event, int at) {
        // A tab travelling on its own lands as itself, no window made or
        // closed for it in between; dropped back here it simply goes in
        // where it was let go, reordering as it returns
        TabState state;
        if (stateFromTabDrag(event->mimeData(), &state)) {
            if (MainWindow *src = windowFromTabDrag(event->mimeData()))
                src->m_tabDragConsumed = true;
            insertTab(at, state, true);
            if (m_tabStrip)
                m_tabStrip->flashRange(at, at);
            event->setDropAction(Qt::MoveAction);
            event->accept();
            return;
        }

        MainWindow *source = windowFromTabDrag(event->mimeData());
        if (!source || source == this) {
            event->ignore();
            return;
        }
        // Taken once the drag carrying that window has finished, the window
        // being the drag's own and still in use until then
        source->m_joinWindow = this;
        source->m_joinAt = at;
        event->setDropAction(Qt::MoveAction);
        event->accept();
    });
    connect(m_tabStrip, &TabStrip::tabDropped, this, [this](QDropEvent *event, int index) {
        const QUrl destination = tabUrl(index);
        // Neither Computer nor the Control Panel is somewhere files can go
        if (!destination.isValid() || Locations::isComputer(destination)
            || Locations::isCollection(destination)
            || Locations::isControlPanel(destination) || Locations::isSearch(destination)) {
            event->ignore();
            return;
        }
        handleDrop(event, destination);
    });

    m_dwellTimer = new QTimer(this);
    m_dwellTimer->setSingleShot(true);
    m_dwellTimer->setInterval(kDwellMs);
    connect(m_dwellTimer, &QTimer::timeout, this, [this] {
        FrequentFolders::instance()->noteUse(m_dwellUrl);
    });

    // Storage Sense runs once, shortly after starting, and says so in the
    // details pane when it actually freed anything
    QTimer::singleShot(30000, this, [this] {
        const QString summary = Settings::storageSenseRun();
        if (!summary.isEmpty())
            m_details->showMessage(summary);
    });

    setupShortcuts();

    // The whole application, so the side buttons navigate wherever the pointer
    // is, the file list and navigation pane consuming presses themselves
    qApp->installEventFilter(this);

    connect(m_places, &NavigationPane::urlActivated, this, &MainWindow::navigateTo);
    connect(m_places, &NavigationPane::newWindowRequested,
            this, &MainWindow::openNewWindow);
    connect(m_places, &NavigationPane::newTabRequested, this, &MainWindow::openInNewTab);
    connect(m_places, &NavigationPane::emptyTrashRequested, this,
            [this] { FileOps::emptyTrash(this); });
    connect(m_places, &NavigationPane::connectDrivesRequested,
            this, &MainWindow::showMountDialog);
    connect(m_places, &NavigationPane::systemPropertiesRequested,
            this, [this] { m_actSystemProperties->trigger(); });
    connect(m_places, &NavigationPane::mapDriveRequested,
            this, &MainWindow::showMapDriveDialog);
    connect(m_places, &NavigationPane::dropped, this, &MainWindow::handleDrop);

    m_loadingTimer = new QTimer(this);
    m_loadingTimer->setSingleShot(true);
    m_loadingTimer->setInterval(kLoadingPlaceholderDelay);
    connect(m_loadingTimer, &QTimer::timeout, this, [this] {
        // The listing may have finished while the timer was running
        if (!m_loading)
            return;
        if (m_stack->currentWidget() == m_loadingPage)
            m_loadingLabel->show();
        // Same delay as the placeholder, and for the same reason
        layoutPathProgress();
        m_pathProgress->show();
    });

    connect(m_model, &DirectoryModel::loadingStarted, this, [this] {
        if (isCollectionView())
            return;
        m_loading = true;
        m_lastLoadFailed = false;
        invalidateSelection();
        // A rename finishing in some other folder has nothing to select here
        m_awaitingRenamed.clear();

        // The page swaps in at once and only the label waits, since leaving the
        // list up means watching the batches trickle in and only then being
        // replaced by a placeholder
        m_loadingLabel->hide();
        if (!isComputerView() && !isControlPanelView())
            m_stack->setCurrentWidget(m_loadingPage);
        m_loadingTimer->start();

        // Already creeping before the bar is shown, so it arrives part filled
        m_pathProgress->hide();
        m_pathProgress->setValue(0);
        m_pathProgressTimer->start();
        updateListMessage();
    });
    connect(m_model, &DirectoryModel::loadingProgress, this, [this](int percent) {
        // Only forwards, the timer possibly having carried the bar past what
        // the lister reports
        m_pathProgress->setValue(qMax(m_pathProgress->value(), percent));
    });
    connect(m_model, &DirectoryModel::loadingFinished, this, [this] {
        if (isCollectionView())
            return;
        m_loading = false;
        m_loadingTimer->stop();
        invalidateSelection();
        // Runs out to full before hiding rather than cutting off partway
        finishPathProgress();
        if (m_stack->currentWidget() == m_loadingPage)
            m_stack->setCurrentWidget(m_listPage);
        // Last chance for a reveal naming something not in this folder
        applyPendingSelection(true);
        if (m_pendingScroll >= 0) {
            m_fileView->setScrollPosition(m_pendingScroll);
            m_pendingScroll = -1;
        }
        updateDetailsPane();
        updateListMessage();
    });

    // A folder created through the new menu goes into rename mode once listed,
    // creating one returning before the lister has seen it
    connect(m_model, &DirectoryModel::itemsAdded, this, [this] {
        invalidateSelection();
        applyPendingSelection(false);
    });

    // The places model populates asynchronously, so on a cold start the drives
    // land after Computer was summarised and the pane would report none
    connect(m_computerModel, &QAbstractItemModel::modelReset, this, [this] {
        if (isComputerView())
            updateDetailsPane();
        // Connecting a drive removes it from the hidden tally
        updateNotification();
    });

    // The same race, the first trail falling back to a generic drive label, and
    // never while the address bar is being typed into, rebuilding the trail
    // destroying the editor along with whatever was half typed in it
    const auto refreshTrail = [this] {
        if (!m_pathEdit)
            setCrumbTrail(currentUrl());
    };
    connect(m_places->placesModel(), &QAbstractItemModel::modelReset, this, refreshTrail);
    connect(m_places->placesModel(), &QAbstractItemModel::rowsInserted, this, refreshTrail);
    connect(m_places->placesModel(), &QAbstractItemModel::rowsRemoved, this, refreshTrail);
    connect(m_model, &DirectoryModel::errorOccurred, this,
            [this](int error, const QString &message, const QUrl &url) {
        if (isCollectionView())
            return;
        // An unreadable directory never completes, so the placeholder has to
        // be torn down here too
        m_loading = false;
        m_lastLoadFailed = true;
        m_loadingTimer->stop();
        stopPathProgress();
        if (m_stack->currentWidget() == m_loadingPage)
            m_stack->setCurrentWidget(m_listPage);
        m_details->showMessage(message);
        updateListMessage();
        reportListingFailure(error, url);
    });

    // Named after whatever it will reverse
    auto *undoManager = KIO::FileUndoManager::self();
    connect(undoManager, &KIO::FileUndoManager::undoAvailable, this,
            [this](bool available) { m_actUndo->setEnabled(available); });
    connect(undoManager, &KIO::FileUndoManager::undoTextChanged, this,
            [this](const QString &text) {
        if (text.isEmpty())
            m_actUndo->setText(tr("Undo"));
        else
            m_actUndo->setText(text);
    });
    // Let FileOps discard its cached clipboard state before refreshing Paste.
    connect(qApp->clipboard(), &QClipboard::dataChanged, this, &MainWindow::updateActionStates,
            Qt::QueuedConnection);

    const QByteArray geometry = Settings::windowGeometry();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    const QByteArray splitter = Settings::splitterState();
    if (!splitter.isEmpty())
        m_splitter->restoreState(splitter);
    m_fileView->setHeaderState(Settings::headerState());
    // The defaults Apply to Folders last put on every folder
    if (const int sortColumn = Settings::defaultSortColumn(); sortColumn >= 0)
        m_fileView->sortBy(sortColumn, Settings::defaultSortOrder() == int(Qt::DescendingOrder)
                                         ? Qt::DescendingOrder : Qt::AscendingOrder);
    if (const int groupColumn = Settings::defaultGroupColumn(); groupColumn >= 0)
        m_fileView->setGroupColumn(groupColumn);

    // Options the views hold rather than read, so a fresh window agrees with
    // the dialog
    m_fileView->setSingleClickToOpen(Settings::singleClickToOpen());
    m_details->setVisible(Settings::detailsPaneVisible());

    // Not a navigation, opening a window not counting as one, though the mode
    // can still send it somewhere other than where it was asked to open
    const QUrl start = locationForMode(startUrl);
    m_pendingModeRedirect = !start.matches(startUrl, QUrl::StripTrailingSlash);
    m_tabs.append(TabState{});
    m_currentTab = 0;
    m_tabStrip->insertTab(0, QIcon(), QString(), QString());
    pushHistory(start);
    showLocation(start);
    updateTabStripVisibility();
}

// The window class a decoration theme matches on is the app id, which Qt reads
// from the desktop file name as the toplevel is made, and that happens inside
// this call rather than at construction, so the name is swapped around it and
// put back for the dialogs
void MainWindow::setVisible(bool visible)
{
    if (!visible) {
        QMainWindow::setVisible(false);
        return;
    }

    const QString dialogs = QGuiApplication::desktopFileName();
    QGuiApplication::setDesktopFileName(QStringLiteral("explorer"));
    QMainWindow::setVisible(true);
    QGuiApplication::setDesktopFileName(dialogs);
    SessionStore::instance()->windowsChanged();
}

MainWindow::~MainWindow()
{
    g_windows.removeOne(this);
    // A window given away to another is no closing, its tabs living on there
    if (m_absorbed)
        SessionStore::instance()->windowsChanged();
    else
        SessionStore::instance()->windowClosed();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    SessionStore::instance()->windowClosing();
    // Its tabs went into another window, whose size is the one to keep
    if (m_absorbed) {
        QMainWindow::closeEvent(event);
        return;
    }

    Settings::setWindowGeometry(saveGeometry());

    // The Control Panel hides the panes, which would otherwise be remembered
    // as closed for every window opened after this one
    if (!m_controlPanelLayout)
        Settings::setSplitterState(m_splitter->saveState());
    Settings::setHeaderState(m_fileView->headerState());
    QMainWindow::closeEvent(event);
}

void MainWindow::buildActions()
{
    // Scoped to the file view rather than the window, a window wide Delete
    // firing with the navigation pane focused and trashing the list's selection
    const auto fileAction = [this](const QString &text, auto slot,
                                   const QKeySequence &key = {}) {
        auto *action = new QAction(text, m_fileView);
        if (!key.isEmpty()) {
            action->setShortcut(key);
            action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            // Parenting only gives ownership, a shortcut being live only once
            // the action is in some widget's own list
            m_fileView->addAction(action);
        }
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    // About the window rather than the selection, so they work whatever has
    // the focus
    const auto windowAction = [this](const QString &text, auto slot,
                                     const QKeySequence &key = {}) {
        auto *action = new QAction(text, this);
        if (!key.isEmpty()) {
            action->setShortcut(key);
            addAction(action);
        }
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    m_actOpen = fileAction(tr("Open"), [this] { openItems(selectedItems()); });
    m_actReveal = fileAction(tr("Open file location"), [this] {
        const auto urls = selectedUrls();
        if (urls.size() == 1 && urls.first().isLocalFile())
            openWindow(KIO::upUrl(urls.first()), urls);
    });
    m_actOpenNewTab = fileAction(tr("Open in new tab"), [this] {
        openInNewTabs(selectedItems());
    });
    m_actOpenNewWindow = fileAction(tr("Open in new window"), [this] {
        openInNewWindow(selectedItems());
    });
    m_actOpenWith = fileAction(tr("Open with..."), [this] {
        FileOps::openWith(selectedItems(), this);
    });
    m_actCut = fileAction(tr("Cut"), [this] {
        FileOps::cutToClipboard(selectedItems());
    }, QKeySequence::Cut);
    m_actCopy = fileAction(tr("Copy"), [this] {
        FileOps::copyToClipboard(selectedItems());
    }, QKeySequence::Copy);
    m_actCopy->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_C),
                              QKeySequence(Qt::CTRL | Qt::Key_Insert)});
    m_actPaste = fileAction(tr("Paste"), [this] {
        if (!isComputerView())
            FileOps::pasteFromClipboard(operationFolder(), this);
    }, QKeySequence::Paste);
    m_actPaste->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_V),
                               QKeySequence(Qt::SHIFT | Qt::Key_Insert)});
    m_actCopyPath = fileAction(tr("Copy as path"), [this] {
        const auto items = selectedItems();
        if (items.isEmpty() && currentUrl().isLocalFile())
            QApplication::clipboard()->setText(
                QStringLiteral("\"%1\"").arg(currentUrl().adjusted(QUrl::StripTrailingSlash).toLocalFile()));
        else
            FileOps::copyPathToClipboard(items);
    }, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    m_actCreateLink = fileAction(tr("Create shortcut"), [this] {
        FileOps::createLink(selectedUrls(), operationFolder(), this);
    }, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V));
    m_actDelete = fileAction(tr("Delete"), [this] {
        FileOps::moveToTrash(selectedUrls(), this);
    }, QKeySequence(Qt::Key_Delete));
    m_actDeleteForever = fileAction(tr("Delete permanently"), [this] {
        FileOps::deletePermanently(selectedUrls(), this);
    }, QKeySequence(Qt::SHIFT | Qt::Key_Delete));
    m_actRename = fileAction(tr("Rename"), &MainWindow::renameSelection,
                             QKeySequence(Qt::Key_F2));
    m_actProperties = fileAction(tr("Properties"), [this] {
        const QList<KFileItem> selection = selectedItems();
        // With nothing selected Win7 reports on the current folder
        if (selection.isEmpty()) {
            if (!isComputerView())
                FileOps::showProperties({KFileItem(operationFolder())}, this);
        } else {
            FileOps::showProperties(selection, this);
        }
    }, QKeySequence(Qt::ALT | Qt::Key_Return));
    m_actProperties->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Return),
                                   QKeySequence(Qt::ALT | Qt::Key_Enter)});
    m_actRestore = fileAction(tr("Restore"), [this] {
        FileOps::restoreFromTrash(selectedUrls(), this);
    });
    m_actRestoreAll = windowAction(tr("Restore all items"), [this] {
        QList<QUrl> urls;
        QAbstractItemModel *listing = m_model->model();
        urls.reserve(listing->rowCount());
        for (int row = 0; row < listing->rowCount(); ++row) {
            const KFileItem item = m_model->itemForIndex(listing->index(row, 0));
            if (!item.isNull())
                urls.append(item.url());
        }
        FileOps::restoreFromTrash(urls, this);
    });
    m_actSelectAll = fileAction(tr("Select all"), [this] {
        if (isCollectionView())
            m_collection->selectAll();
        else
            m_fileView->selectAll();
    }, QKeySequence::SelectAll);
    m_actInvertSelection = fileAction(tr("Invert selection"), [this] {
        // The collection on show, not the file list hidden behind it
        if (isCollectionView())
            m_collection->invertSelection();
        else
            m_fileView->invertSelection();
    });

    m_actUndo = windowAction(tr("Undo"), [this] {
        // With a text field holding the keyboard, Ctrl+Z undoes the text
        // there; the event filter answers it instead of this action.
        if (qobject_cast<QLineEdit *>(QApplication::focusWidget())
            || qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            return;
        KIO::FileUndoManager::self()->uiInterface()->setParentWidget(this);
        FileOps::undo();
    }, QKeySequence::Undo);
    m_actUndo->setEnabled(FileOps::isUndoAvailable());
#if KIO_VERSION >= QT_VERSION_CHECK(6, 17, 0)
    auto *manager = KIO::FileUndoManager::self();
    // Window wide like Undo, since the two are one pair: Ctrl+Y and
    // Ctrl+Shift+Z, with the same text-field guard as Undo.
    m_actRedo = windowAction(tr("Redo"), [this, manager] {
        if (qobject_cast<QLineEdit *>(QApplication::focusWidget())
            || qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            return;
        manager->uiInterface()->setParentWidget(this);
        manager->redo();
    }, QKeySequence(Qt::CTRL | Qt::Key_Y));
    m_actRedo->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Y),
                             QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    m_actRedo->setEnabled(manager->isRedoAvailable());
    if (!manager->redoText().isEmpty())
        m_actRedo->setText(manager->redoText());
    connect(manager, &KIO::FileUndoManager::redoAvailable, m_actRedo, &QAction::setEnabled);
    connect(manager, &KIO::FileUndoManager::redoTextChanged, this, [this](const QString &text) {
        m_actRedo->setText(text.isEmpty() ? tr("Redo") : text);
    });
#endif

    m_actRefresh = windowAction(tr("Refresh"), &MainWindow::refresh,
                                QKeySequence(Qt::Key_F5));
    m_actRefresh->setShortcuts({QKeySequence(Qt::Key_F5), QKeySequence(Qt::CTRL | Qt::Key_R)});
    m_actEmptyTrash = windowAction(tr("Empty Recycle Bin"), [this] {
        FileOps::emptyTrash(this);
    });
    m_actOpenTerminal = windowAction(tr("Open in Terminal"), [this] {
        FileOps::openTerminalAt(operationFolder(), this);
    }, QKeySequence(Qt::SHIFT | Qt::Key_F4));
    m_actNewWindow = windowAction(tr("New window"), [this] {
        openNewWindow(currentUrl());
    }, QKeySequence::New);
    // Ctrl+W closes the tab, as in Windows 11, and the window with its last
    m_actNewTab = windowAction(tr("New tab"), &MainWindow::newTab,
                               QKeySequence(Qt::CTRL | Qt::Key_T));
    m_actCloseTab = windowAction(tr("Close tab"), [this] { closeTab(m_currentTab); });
    m_actCloseTab->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_W),
                                 QKeySequence(Qt::CTRL | Qt::Key_F4)});
    addAction(m_actCloseTab);
    m_actReopenTab = windowAction(tr("Reopen closed tab"), &MainWindow::reopenClosedTab,
                                  QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T));
    m_actReopenTab->setEnabled(false);
    m_actClose = windowAction(tr("Close"), [this] { close(); },
                              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W));
    m_actUp = windowAction(tr("Up one level"), &MainWindow::goUp,
                           QKeySequence(Qt::ALT | Qt::Key_Up));
    m_actUp->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Up),
                           QKeySequence(Qt::CTRL | Qt::Key_Up)});
    m_actConnectDrives = windowAction(tr("Connect drives..."),
                                      &MainWindow::showMountDialog);
    m_actMapDrive = windowAction(tr("Map network drive..."),
                                 &MainWindow::showMapDriveDialog);
    m_actSystemProperties = windowAction(tr("System properties"), [this] {
        if (Settings::appMode() == Settings::AppMode::ExplorerOnly) {
            openSystemApplication({QStringLiteral("org.kde.kinfocenter")});
            return;
        }
        const QString page = ControlPanel::PageRegistry::pathFor(ControlPanel::PageId::System);
        navigateTo(Locations::controlPanel(page));
    });
    m_actExtract = windowAction(tr("Extract All..."), &MainWindow::extractSelection);
    m_actOptions = windowAction(tr("Folder and search options"), [this] {
        showOptionsDialog(OptionsDialog::Tab::General);
    });
    m_actOpenAsAdmin = windowAction(tr("Run as Administrator"),
                                    &MainWindow::openAsAdministrator);

    m_actPreviewPane = windowAction(tr("Preview pane"), [this](bool on) {
        Settings::setPreviewPaneVisible(on);
        // Remembered but not shown on a Control Panel page, which has no files
        m_previewPane->setVisible(on && !isControlPanelView());
        if (on)
            m_previewPane->setItems(selectedItems());
    }, QKeySequence(Qt::ALT | Qt::Key_P));
    m_actPreviewPane->setCheckable(true);
    m_actPreviewPane->setChecked(Settings::previewPaneVisible());

    m_actDetailsPane = windowAction(tr("Details pane"), [this](bool on) {
        Settings::setDetailsPaneVisible(on);
        m_details->setVisible(on && !isControlPanelView());
    }, QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_P));
    m_actDetailsPane->setCheckable(true);
    m_actDetailsPane->setChecked(Settings::detailsPaneVisible());

    m_actNewFolder = windowAction(tr("New folder"), &MainWindow::createNewFolder,
                                  QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
    m_actOpenControlPanel = windowAction(tr("Open Control Panel"), [this] {
        if (Settings::appMode() == Settings::AppMode::ExplorerOnly)
            openSystemApplication({QStringLiteral("systemsettings")});
        else
            navigateTo(Locations::controlPanel());
    });

    m_actShowHidden = windowAction(tr("Show hidden files"), [this](bool on) {
        m_model->setShowHiddenFiles(on);
        m_places->setShowHiddenFiles(on);
    }, QKeySequence(Qt::CTRL | Qt::Key_H));
    m_actShowHidden->setCheckable(true);
    m_actShowHidden->setChecked(Settings::showHiddenFiles());

    m_actHideExtensions = windowAction(tr("Hide extensions for known file types"),
                                       [this](bool on) {
        Settings::setHideKnownExtensions(on);
        m_model->refreshDisplayNames();
        if (isCollectionView())
            reloadCollection();
    });
    m_actHideExtensions->setCheckable(true);
    m_actHideExtensions->setChecked(Settings::hideKnownExtensions());

    m_actUseCheckBoxes = windowAction(tr("Use check boxes to select items"),
                                      [this](bool on) {
        Settings::setUseCheckBoxes(on);
        m_fileView->setCheckBoxesVisible(on);
    });
    m_actUseCheckBoxes->setCheckable(true);
    m_actUseCheckBoxes->setChecked(Settings::useCheckBoxes());

    // In Win7's own order, on Win7's own shortcuts
    m_viewModeGroup = new QActionGroup(this);
    const std::pair<const char *, Settings::ViewMode> modes[] = {
        {QT_TR_NOOP("Extra large icons"), Settings::ViewMode::ExtraLargeIcons},
        {QT_TR_NOOP("Large icons"),       Settings::ViewMode::LargeIcons},
        {QT_TR_NOOP("Medium icons"),      Settings::ViewMode::MediumIcons},
        {QT_TR_NOOP("Small icons"),       Settings::ViewMode::SmallIcons},
        {QT_TR_NOOP("List"),              Settings::ViewMode::List},
        {QT_TR_NOOP("Details"),           Settings::ViewMode::Details},
        {QT_TR_NOOP("Tiles"),             Settings::ViewMode::Tiles},
        {QT_TR_NOOP("Content"),           Settings::ViewMode::Content},
    };
    int index = 0;
    for (const auto &[label, mode] : modes) {
        // Ctrl+Shift+1 for the first mode, Ctrl+Shift+2 for the next, and so on
        const Qt::Key digit = Qt::Key(Qt::Key_1 + index);

        auto *action = new QAction(tr(label), this);
        action->setCheckable(true);
        action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | digit));
        action->setData(int(mode));
        connect(action, &QAction::triggered, this, [this, mode] { setViewMode(mode); });
        m_viewModeGroup->addAction(action);
        addAction(action);
        ++index;
    }

    m_sortGroup = new QActionGroup(this);
    const std::pair<const char *, int> sorts[] = {
        {QT_TR_NOOP("Name"),          DirectoryModel::Name},
        {QT_TR_NOOP("Date modified"), DirectoryModel::ModifiedTime},
        {QT_TR_NOOP("Date created"),  DirectoryModel::CreationTime},
        {QT_TR_NOOP("Type"),          DirectoryModel::Type},
        {QT_TR_NOOP("Size"),          DirectoryModel::Size},
    };
    for (const auto &[label, column] : sorts) {
        auto *action = new QAction(tr(label), this);
        action->setCheckable(true);
        action->setData(column);
        connect(action, &QAction::triggered, this, [this, column] {
            m_fileView->sortBy(column, m_model->sortOrder());
        });
        m_sortGroup->addAction(action);
    }

    // Separate from the sort actions, a listing being able to group by type
    // and sort by date at once
    m_groupGroup = new QActionGroup(this);
    const std::pair<const char *, int> groups[] = {
        {QT_TR_NOOP("(None)"),        -1},
        {QT_TR_NOOP("Name"),          DirectoryModel::Name},
        {QT_TR_NOOP("Date modified"), DirectoryModel::ModifiedTime},
        {QT_TR_NOOP("Date created"),  DirectoryModel::CreationTime},
        {QT_TR_NOOP("Date accessed"), DirectoryModel::AccessTime},
        {QT_TR_NOOP("Type"),          DirectoryModel::Type},
        {QT_TR_NOOP("Size"),          DirectoryModel::Size},
    };
    for (const auto &[label, column] : groups) {
        auto *action = new QAction(tr(label), this);
        action->setCheckable(true);
        action->setChecked(column == -1);
        action->setData(column);
        connect(action, &QAction::triggered, this, [this, column] {
            m_fileView->setGroupColumn(column);
        });
        m_groupGroup->addAction(action);
    }

    auto *orderGroup = new QActionGroup(this);
    m_sortAscending = new QAction(tr("Ascending"), this);
    m_sortDescending = new QAction(tr("Descending"), this);
    for (QAction *action : {m_sortAscending, m_sortDescending}) {
        action->setCheckable(true);
        orderGroup->addAction(action);
    }
    connect(m_sortAscending, &QAction::triggered, this, [this] {
        m_fileView->sortBy(m_model->sortColumn(), Qt::AscendingOrder);
    });
    connect(m_sortDescending, &QAction::triggered, this, [this] {
        m_fileView->sortBy(m_model->sortColumn(), Qt::DescendingOrder);
    });

    // The desktop's own menu supplies the folder command, the templates and
    // the naming dialog that avoids collisions
    m_newFileMenu = new KNewFileMenu(this);
    m_newFileMenu->setParentWidget(this);
    m_newFileMenu->setText(tr("New"));
    const auto rememberCreated = [this](const QUrl &url) {
        // Selected and renamed once the lister sees it
        m_pendingSelection = {url};
        m_pendingRename = true;
    };
    connect(m_newFileMenu, &KNewFileMenu::directoryCreated, this, rememberCreated);
    connect(m_newFileMenu, &KNewFileMenu::fileCreated, this, rememberCreated);

    m_itemActions = new KFileItemActions(this);
    m_itemActions->setParentWidget(this);
}

void MainWindow::buildMenuBar()
{
    QMenuBar *bar = menuBar();

    QMenu *file = bar->addMenu(tr("&File"));
    file->addAction(m_newFileMenu);
    file->addSeparator();
    file->addAction(m_actOpen);
    file->addAction(m_actOpenNewTab);
    file->addAction(m_actOpenNewWindow);
    file->addAction(m_actOpenWith);
    file->addAction(tr("Offline files"), this, [this] {
        const auto folder = RemoteFiles::offlineFolder(this);
        if (folder.isValid())
            navigateTo(folder);
    });
    file->addSeparator();
    file->addAction(m_actCreateLink);
    file->addAction(m_actRename);
    file->addAction(m_actDelete);
    file->addSeparator();
    file->addAction(m_actProperties);
    file->addSeparator();
    file->addAction(m_actNewWindow);
    file->addAction(m_actNewTab);
    file->addAction(m_actReopenTab);
    addClosedTabsMenu(file);
    file->addSeparator();
    file->addAction(m_actCloseTab);
    file->addAction(m_actClose);

    QMenu *edit = bar->addMenu(tr("&Edit"));
    edit->addAction(m_actUndo);
    if (m_actRedo)
        edit->addAction(m_actRedo);
    edit->addSeparator();
    edit->addAction(m_actCut);
    edit->addAction(m_actCopy);
    edit->addAction(m_actPaste);
    edit->addAction(tr("Interrupted transfers..."), this, [this] { FileOps::recoverTransfers(this); });
    edit->addAction(m_actCopyPath);
    edit->addSeparator();
    edit->addAction(m_actSelectAll);
    edit->addAction(m_actInvertSelection);

    QMenu *view = bar->addMenu(tr("&View"));
    for (QAction *action : m_viewModeGroup->actions())
        view->addAction(action);
    view->addSeparator();
    QMenu *sort = view->addMenu(tr("Sort by"));
    for (QAction *action : m_sortGroup->actions())
        sort->addAction(action);
    sort->addSeparator();
    sort->addAction(m_sortAscending);
    sort->addAction(m_sortDescending);

    QMenu *group = view->addMenu(tr("Group by"));
    for (QAction *action : m_groupGroup->actions())
        group->addAction(action);
    view->addSeparator();
    view->addAction(m_actShowHidden);
    view->addAction(m_actHideExtensions);
    view->addAction(m_actUseCheckBoxes);
    view->addSeparator();
    view->addAction(m_actRefresh);

    QMenu *tools = bar->addMenu(tr("&Tools"));
    tools->addAction(m_actConnectDrives);
    tools->addAction(m_actMapDrive);
    tools->addSeparator();
    tools->addAction(m_actOpenTerminal);
    tools->addAction(m_actOpenAsAdmin);
    tools->addSeparator();
    tools->addAction(m_actEmptyTrash);

    QMenu *go = bar->addMenu(tr("&Go"));
    go->addAction(m_actUp);
    go->addSeparator();
    go->addAction(tr("Computer"), this,
                  [this] { navigateTo(Locations::computer()); });
    m_actGoControlPanel = go->addAction(tr("Control Panel"), this,
                                        [this] { navigateTo(Locations::controlPanel()); });
    auto *home = go->addAction(tr("Home"), this, [this] { navigateTo(Locations::home()); });
    home->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Home));
    addAction(home);
    go->addAction(tr("Gallery"), this, [this] { navigateTo(Locations::gallery()); });
    go->addAction(tr("User folder"), this, [this] {
        navigateTo(QUrl::fromLocalFile(QDir::homePath()));
    });
    go->addAction(tr("Recycle Bin"), this, [this] {
        navigateTo(QUrl(QStringLiteral("trash:/")));
    });

    QMenu *help = bar->addMenu(tr("&Help"));
    help->addAction(tr("About Explorer"), this,
                    &MainWindow::showAboutDialog);
}

void MainWindow::setupShortcuts()
{
    // Shortcuts with no menu entry of their own, all of them window wide since
    // they are about where the keyboard goes rather than the selection
    const auto add = [this](const QList<QKeySequence> &keys, auto slot) {
        auto *action = new QAction(this);
        action->setShortcuts(keys);
        connect(action, &QAction::triggered, this, slot);
        addAction(action);
        return action;
    };

    // Backspace for back is added because Qt's standard sequence omits it here,
    // and a focused text field claims it first through an override, so binding
    // it window wide is safe
    add({QKeySequence(Qt::ALT | Qt::Key_Left), QKeySequence(Qt::Key_Back),
         QKeySequence(Qt::Key_Backspace)},
        [this] { goBack(); });
    add({QKeySequence(Qt::ALT | Qt::Key_Right), QKeySequence(Qt::Key_Forward)},
        [this] { goForward(); });

    // One of these also drops the history
    add({QKeySequence(Qt::CTRL | Qt::Key_L), QKeySequence(Qt::ALT | Qt::Key_D)},
        [this] { focusPathEdit(false); });
    add({QKeySequence(Qt::Key_F4), QKeySequence(Qt::ALT | Qt::Key_Down)},
        [this] { focusPathEdit(true); });

    add({QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E)}, [this] {
        if (isControlPanelView())
            return;
        QUrl folder = operationFolder();
        const auto items = selectedItems();
        if (isComputerView()) {
            const auto drive = m_computerView->selectedIndex().data(ComputerModel::UrlRole).toUrl();
            if (drive.isValid())
                folder = drive;
        } else if (items.size() == 1 && items.first().isDir()) {
            folder = items.first().url();
        }
        m_places->show();
        m_places->revealFolder(folder.isValid() ? folder : currentUrl());
    });

    add({QKeySequence(Qt::CTRL | Qt::Key_E), QKeySequence(Qt::CTRL | Qt::Key_F),
         QKeySequence(Qt::Key_F3)},
        &MainWindow::focusSearchBox);

    // Windows 11's tab keys, Ctrl+9 being the last tab whatever the count
    add({QKeySequence(Qt::CTRL | Qt::Key_Tab), QKeySequence(Qt::CTRL | Qt::Key_PageDown)},
        [this] { cycleTab(1); });
    add({QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab),
         QKeySequence(Qt::CTRL | Qt::Key_Backtab),
         QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab),
         QKeySequence(Qt::CTRL | Qt::Key_PageUp)},
        [this] { cycleTab(-1); });
    for (int digit = 1; digit <= 9; ++digit) {
        add({QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_0 + digit))}, [this, digit] {
            const int index = digit == 9 ? int(m_tabs.size()) - 1 : digit - 1;
            if (index < m_tabs.size())
                switchToTab(index);
        });
    }

    add({QKeySequence(Qt::Key_F6)}, [this] { cyclePanes(true); });
    add({QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K)},
        [this] { duplicateTab(m_currentTab); });
    add({QKeySequence(Qt::SHIFT | Qt::Key_F6)}, [this] { cyclePanes(false); });
    add({QKeySequence(Qt::Key_F10)}, [this] { activateClassicMenu(); });

    add({QKeySequence(Qt::Key_F11)}, [this] {
        // Going full screen takes the frame and its glass area with it, and Qt
        // reparents the inset content back so nothing has to be undone here
        if (isFullScreen())
            showNormal();
        else
            showFullScreen();
    });
}

void MainWindow::activateClassicMenu()
{
    auto *bar = menuBar();
    if (bar->isHidden()) {
        m_temporaryMenuBar = true;
        bar->show();
    }
    bar->setFocus(Qt::MenuBarFocusReason);
    if (!bar->actions().isEmpty())
        bar->setActiveAction(bar->actions().first());
}

bool MainWindow::handleListKey(QWidget *focus, QKeyEvent *key)
{
    // Only the view itself, never its inline editor or a neighbouring pane.
    auto *view = qobject_cast<QAbstractItemView *>(focus);
    if (!view)
        return false;
    const bool drive = m_computerView->isAncestorOf(view);
    const bool collection = isCollectionView() && m_collection->focusProxy() == view;
    const bool files = m_fileView->currentView() == view;
    if (!drive && !collection && !files)
        return false;

    const auto mods = key->modifiers() & ~Qt::KeypadModifier;
    if (files && key->key() == Qt::Key_D && mods == Qt::ControlModifier) {
        // Ctrl+D never invokes permanent deletion, even in the Recycle Bin.
        // A disabled action does not swallow the chord.
        if (key->isAutoRepeat() || !m_actDelete->isEnabled())
            return key->isAutoRepeat();
        m_actDelete->trigger();
        return true;
    }
    if ((key->key() == Qt::Key_F10 && mods == Qt::ShiftModifier)
        || (key->key() == Qt::Key_Menu && mods == Qt::NoModifier)) {
        const QRect visible = view->visualRect(view->currentIndex()).intersected(view->viewport()->rect());
        const QPoint pos = view->viewport()->mapToGlobal(
            visible.isEmpty() ? QPoint(8, 8) : visible.center());
        if (drive)
            showComputerContextMenu(m_computerView->selectedIndex().data(ComputerModel::UrlRole).toUrl(), pos);
        else if (collection)
            Q_EMIT m_collection->menuRequested(pos);
        else
            showContextMenu(pos, !selectedItems().isEmpty());
        return true;
    }
    const QUrl driveUrl = drive
        ? m_computerView->selectedIndex().data(ComputerModel::UrlRole).toUrl() : QUrl();
    // On the drives page the path chords work where the file commands do
    // not: Ctrl+C copies the drive, Ctrl+Shift+C its path. Delete stays
    // disabled, as it always has been here.
    if (drive && driveUrl.isValid() && key->key() == Qt::Key_C
        && mods.testFlag(Qt::ControlModifier)) {
        if (!key->isAutoRepeat()) {
            if (mods.testFlag(Qt::ShiftModifier))
                FileOps::copyPathToClipboard({KFileItem(driveUrl)});
            else
                FileOps::copyToClipboard({KFileItem(driveUrl)});
        }
        return true;
    }
    if (key->key() != Qt::Key_Return && key->key() != Qt::Key_Enter)
        return false;
    // Holding Enter down must not stack dialogs or opens: only the first
    // press of a chord acts, the repeats are consumed quietly.
    if (key->isAutoRepeat())
        return true;
    // Alt is tested as a flag, not an exact match, so Alt+Shift, Alt+Ctrl
    // and AltGr reach Properties too. A branch whose action is disabled
    // does not swallow the chord; the view gets it instead.
    if (mods.testFlag(Qt::AltModifier)) {
        if (drive && driveUrl.isValid()) {
            FileOps::showProperties({KFileItem(driveUrl)}, this);
            return true;
        }
        if (drive) {
            m_actSystemProperties->trigger();
            return true;
        }
        if (m_actProperties->isEnabled()) {
            m_actProperties->trigger();
            return true;
        }
        return false;
    }
    if (mods == Qt::ShiftModifier) {
        if (drive && driveUrl.isValid()) {
            openNewWindow(driveUrl);
            return true;
        }
        if (!drive && m_actOpenNewWindow->isEnabled()) {
            m_actOpenNewWindow->trigger();
            return true;
        }
        return false;
    }
    if (mods == Qt::ControlModifier || mods == (Qt::ControlModifier | Qt::ShiftModifier)) {
        const bool activate = mods.testFlag(Qt::ShiftModifier);
        if (drive && driveUrl.isValid()) {
            openInNewTab(driveUrl, activate);
            return true;
        }
        if (!drive && m_actOpenNewTab->isEnabled()) {
            openInNewTabs(selectedItems(), activate);
            return true;
        }
        return false;
    }
    return false;
}

bool MainWindow::handleNavKey(QWidget *focus, QKeyEvent *key)
{
    if (!focus || !m_places->isAncestorOf(focus))
        return false;

    const QUrl url = m_places->selectedUrl();
    const auto mods = key->modifiers() & ~Qt::KeypadModifier;
    const int code = key->key();
    const bool ctrl = mods.testFlag(Qt::ControlModifier);
    const bool shift = mods.testFlag(Qt::ShiftModifier);

    // Where a paste or a shortcut lands: the selected folder, or the
    // folder above a selected file. Headings have nowhere to land.
    const auto pasteTarget = [url]() -> QUrl {
        if (url.isLocalFile())
            return QFileInfo(url.toLocalFile()).isDir() ? url : KIO::upUrl(url);
        if (url.isValid() && !Locations::isComputer(url) && !Locations::isCollection(url)
            && url.scheme() != QLatin1String("trash"))
            return url;
        return {};
    };

    if (ctrl && shift && code == Qt::Key_C) {
        if (!url.isValid())
            return false;
        FileOps::copyPathToClipboard({KFileItem(url)});
        return true;
    }
    if (ctrl && !shift && code == Qt::Key_C) {
        if (!url.isValid())
            return false;
        FileOps::copyToClipboard({KFileItem(url)});
        return true;
    }
    if (ctrl && !shift && code == Qt::Key_X) {
        if (!url.isValid())
            return false;
        FileOps::cutToClipboard({KFileItem(url)});
        return true;
    }
    if (ctrl && shift && code == Qt::Key_V) {
        const QUrl target = pasteTarget();
        if (!target.isValid())
            return false;
        const QMimeData *mime = QApplication::clipboard()->mimeData();
        const QList<QUrl> urls = mime ? KUrlMimeData::urlsFromMimeData(mime) : QList<QUrl>();
        if (urls.isEmpty())
            return false;
        FileOps::createLink(urls, target, this);
        return true;
    }
    if ((ctrl && !shift && code == Qt::Key_V)
        || (!ctrl && shift && code == Qt::Key_Insert)) {
        const QUrl target = pasteTarget();
        if (!target.isValid())
            return false;
        FileOps::pasteFromClipboard(target, this);
        return true;
    }
    if (code == Qt::Key_Delete && !ctrl && url.isLocalFile()
        && url.scheme() != QLatin1String("trash")) {
        if (key->isAutoRepeat())
            return true;
        if (shift)
            FileOps::deletePermanently({url}, this);
        else
            FileOps::moveToTrash({url}, this);
        return true;
    }
    if (code == Qt::Key_F2 && !ctrl && !shift && url.isLocalFile()) {
        if (key->isAutoRepeat())
            return true;
        bool ok = false;
        const QString entered = QInputDialog::getText(
            this, tr("Rename"), tr("Name:"), QLineEdit::Normal,
            QFileInfo(url.toLocalFile()).fileName(), &ok);
        if (ok)
            FileOps::rename(url, entered, this);
        return true;
    }
    // Ctrl+A stays with the tree's own handling, and everything else is
    // not this pane's business.
    return false;
}

bool MainWindow::handleZoomKey(QWidget *focus, QKeyEvent *key)
{
    // A text field keeps its chords; the view sizes are the list's concern.
    if (qobject_cast<QLineEdit *>(focus) || qobject_cast<QTextEdit *>(focus)
        || qobject_cast<QPlainTextEdit *>(focus))
        return false;
    if (isControlPanelView() || isCollectionView())
        return false;

    const auto mods = key->modifiers();
    if (!mods.testFlag(Qt::ControlModifier))
        return false;
    const int code = key->key();
    // Ctrl+numpad-Plus keeps its column-fit meaning in Details, so the
    // zoom takes the main keyboard's Plus and Equal instead; fit-to-width
    // is also on Ctrl+* there.
    if (code == Qt::Key_Plus && mods.testFlag(Qt::KeypadModifier))
        return false;
    if (code == Qt::Key_Plus || code == Qt::Key_Equal) {
        zoomBySteps(-1);
        return true;
    }
    if (code == Qt::Key_Minus) {
        zoomBySteps(1);
        return true;
    }
    if (code == Qt::Key_0) {
        resetZoom();
        return true;
    }
    return false;
}

void MainWindow::focusPathEdit(bool dropHistory)
{
    // Already editing, where Win7 selects again rather than doing nothing
    if (m_pathEdit) {
        m_pathEdit->setFocus();
        m_pathEdit->selectAll();
    } else {
        beginPathEdit();
    }

    if (dropHistory)
        showPathHistoryMenu();
}

void MainWindow::showPathHistoryMenu()
{
    const QStringList paths = Settings::recentPaths();
    if (paths.isEmpty() || !m_pathBox)
        return;

    QMenu menu(this);
    for (const QString &path : paths) {
        QAction *action = menu.addAction(path);
        connect(action, &QAction::triggered, this, [this, path] {
            QUrl target = controlPanelFromTyped(path);
            if (!target.isValid()) {
                target = AddressPath::resolve(path, currentUrl());
            }
            if (target.isValid())
                navigateTo(target);
        });
    }

    // Under the address box and the same width, the way Win7 drops it
    menu.setMinimumWidth(m_pathBox->width());
    // The editor keeps the keyboard, a menu taking focus for a reason the
    // event filter does not treat as clicking away
    menu.exec(m_pathBox->mapToGlobal(QPoint(0, m_pathBox->height())));
}

void MainWindow::focusSearchBox()
{
    if (!m_searchBox->isEnabled())
        return;   // Computer has no folder to search
    m_searchBox->setFocus();
    m_searchBox->selectAll();
}

void MainWindow::cyclePanes(bool forward)
{
    // In Win7's order, and the address bar is entered by starting an edit, the
    // only way it can hold the keyboard
    enum Pane { NavigationPaneStop, AddressStop, ListStop, SearchStop, StopCount };

    QWidget *focus = qApp->focusWidget();
    int current = ListStop;
    if (m_pathEdit && (focus == m_pathEdit || m_pathEdit->isAncestorOf(focus)))
        current = AddressStop;
    else if (focus == m_searchBox)
        current = SearchStop;
    else if (focus && m_places->isAncestorOf(focus))
        current = NavigationPaneStop;

    // Skips stops that cannot take the keyboard, so on the Computer page this
    // steps past the search box rather than appearing to do nothing
    for (int step = 1; step < StopCount; ++step) {
        // Going backwards by one is the same as going forwards by all but one,
        // which keeps the result from going negative before the wrap around
        const int offset = forward ? step : StopCount - step;
        const int next = (current + offset) % StopCount;
        switch (next) {
        case NavigationPaneStop:
            // Hidden on Control Panel pages, or by the user
            if (m_places->isHidden())
                continue;
            m_places->setFocus(Qt::TabFocusReason);
            return;
        case AddressStop:
            focusPathEdit(false);
            return;
        case ListStop:
            if (m_pathEdit)
                endPathEdit();
            if (isComputerView())
                m_computerView->focusView();
            else if (isCollectionView())
                m_collection->setFocus(Qt::TabFocusReason);
            else if (isControlPanelView())
                m_controlPanelView->setFocus(Qt::TabFocusReason);
            else
                m_fileView->focusView();
            return;
        case SearchStop:
            if (!m_searchBox->isEnabled())
                continue;
            if (m_pathEdit)
                endPathEdit();
            focusSearchBox();
            return;
        }
    }
}

void MainWindow::buildNavigationBar()
{
    m_navBar = new QWidget;
    auto *navColumn = new QVBoxLayout(m_navBar);
    navColumn->setContentsMargins(0, 0, 0, 0);
    navColumn->setSpacing(0);

    auto *tabRow = new QWidget;
    auto *tabsLayout = new QHBoxLayout(tabRow);
    tabsLayout->setContentsMargins(0, 0, 5, 0);
    tabsLayout->setSpacing(0);
    m_tabStrip = new TabStrip;
    tabsLayout->addWidget(m_tabStrip, 1);
    if (useIntegratedCaption()) {
        const QString resource = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                         QStringLiteral("smod/decorations/Aero.smod.rcc"));
        if (!resource.isEmpty())
            QResource::registerResource(resource);
        m_captionButtons = new QWidget;
        auto *buttons = new QHBoxLayout(m_captionButtons);
        buttons->setContentsMargins(0, 0, 0, 0);
        buttons->setSpacing(0);
        auto *minimize = new CaptionButton(QStringLiteral("minimize"), tr("Minimize"), m_captionButtons);
        auto *maximize = new CaptionButton(QStringLiteral("maximize"), tr("Maximize"), m_captionButtons);
        auto *close = new CaptionButton(QStringLiteral("close"), tr("Close"), m_captionButtons);
        buttons->addWidget(minimize);
        buttons->addWidget(maximize);
        buttons->addWidget(close);
        connect(minimize, &QAbstractButton::clicked, this, &QWidget::showMinimized);
        connect(maximize, &QAbstractButton::clicked, this, [this] {
            if (isMaximized())
                showNormal();
            else
                showMaximized();
        });
        connect(close, &QAbstractButton::clicked, this, &QWidget::close);
        tabsLayout->addWidget(m_captionButtons, 0, Qt::AlignTop);
    }
    navColumn->addWidget(tabRow);

    auto *navRow = new QWidget;
    navRow->setObjectName(QStringLiteral("explorerNavigationRow"));
    navRow->setStyleSheet(QStringLiteral(
        "#explorerNavigationRow {"
        " border: 1px solid rgba(93, 117, 139, 200);"
        " border-bottom: none;"
        " border-top-left-radius: 4px;"
        " border-top-right-radius: 4px;"
        " background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
        " stop:0 rgba(251, 254, 255, 245),"
        " stop:0.48 rgba(238, 247, 253, 240),"
        " stop:0.55 rgba(229, 240, 250, 245),"
        " stop:1 rgba(250, 252, 253, 255));"
        "}"));
    navRow->setFixedHeight(31);
    navColumn->addWidget(navRow);
    auto *layout = new QHBoxLayout(navRow);
    layout->setContentsMargins(6, 1, 8, 1);
    layout->setSpacing(4);
    // Both fields are 24px in a 29px row; centred, their baselines agree
    // instead of the search box riding a few pixels high
    layout->setAlignment(Qt::AlignVCenter);

    auto *historyButtons = new Aero::NavButtons(navRow);
    layout->addWidget(historyButtons);
    m_backBtn = historyButtons->back();
    m_forwardBtn = historyButtons->forward();
    m_backBtn->setAccessibleName(tr("Back"));
    m_forwardBtn->setAccessibleName(tr("Forward"));
    m_backBtn->setToolTip(tr("Back (Alt+Left)"));
    m_forwardBtn->setToolTip(tr("Forward (Alt+Right)"));
    connect(m_backBtn, &QPushButton::clicked, this, &MainWindow::goBack);
    connect(m_forwardBtn, &QPushButton::clicked, this, &MainWindow::goForward);

    auto *recentMenu = new QMenu(historyButtons);
    connect(recentMenu, &QMenu::aboutToShow, this, [this, recentMenu] {
        recentMenu->clear();

        // Newest first, walking the history backwards
        const int oldestShown = qMax(0, int(m_history.size()) - kMaxRecentEntries);
        for (int i = m_history.size() - 1; i >= oldestShown; --i) {
            const QUrl url = m_history.at(i);
            const QList<Crumb> crumbs = crumbsFor(url);
            QString label = url.toString();
            if (!crumbs.isEmpty())
                label = crumbs.last().label;

            QAction *action = recentMenu->addAction(locationIcon(url), label);
            action->setCheckable(true);
            action->setChecked(i == m_historyIndex);
            connect(action, &QAction::triggered, this, [this, i] {
                // Moves within the history rather than pushing an entry, so
                // forward can still return
                visitHistory(i);
            });
        }
    });
    historyButtons->setMenu(recentMenu);
    historyButtons->menuButton()->setAccessibleName(tr("Recent locations"));
    historyButtons->menuButton()->setToolTip(tr("Recent locations"));

    // On the theme's glass texture so the box matches the search field, and
    // scoped by name so the child labels are unaffected
    m_pathBox = new QWidget;
    m_pathBox->setObjectName("addressBox");
    m_pathBox->setStyleSheet(
        "#addressBox { border-image: url(:/AeroQt/transpbg/entry/normal.png) 4 4 4 4 repeat; border-width: 4px; }"
        "#addressBox:hover { border-image: url(:/AeroQt/transpbg/entry/hover.png) 4 4 4 4 repeat; }"
    );
    m_pathBox->setFixedHeight(24);
    // Clicking the bar's empty space starts editing the path
    m_pathBox->setCursor(Qt::IBeamCursor);
    auto *pathBoxLayout = new QHBoxLayout(m_pathBox);
    pathBoxLayout->setContentsMargins(0, 2, 2, 2);
    pathBoxLayout->setSpacing(0);

    auto *crumbArea = new QWidget;
    crumbArea->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_pathLayout = new QHBoxLayout(crumbArea);
    m_pathLayout->setContentsMargins(4, 0, 4, 0);
    m_pathLayout->setSpacing(4);
    pathBoxLayout->addWidget(crumbArea, 1);

    m_actRefresh->setIcon(Aero::themeIcon({"view-refresh", "reload"}));
    auto *refreshButton = new QToolButton;
    refreshButton->setDefaultAction(m_actRefresh);
    refreshButton->setAccessibleName(m_actRefresh->text());
    refreshButton->setToolTip(tr("Refresh (F5)"));
    refreshButton->setIconSize(QSize(16, 16));
    refreshButton->setFixedWidth(24);
    refreshButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    refreshButton->setCursor(Qt::ArrowCursor);
    refreshButton->setStyleSheet(QStringLiteral(
        "QToolButton { border: none; border-left: 1px solid #a9b6c3; background: transparent; }"
        "QToolButton:hover, QToolButton:focus { background: #e4eef7; }"
        "QToolButton:pressed { background: #d6e4f0; }"));
    pathBoxLayout->addWidget(refreshButton);

    // Inside the box rather than in the layout, positioned by hand and lowered
    // behind the crumbs, which have no background and read straight over it
    m_pathProgress = new QProgressBar(m_pathBox);
    m_pathProgress->setRange(0, 100);
    m_pathProgress->setTextVisible(false);
    // A child taking the click would leave a dead strip across the bar
    m_pathProgress->setAttribute(Qt::WA_TransparentForMouseEvents);
    // An effect rather than colours of its own, so the bar stays the real
    // style's rather than an imitation of it
    auto *fade = new QGraphicsOpacityEffect(m_pathProgress);
    fade->setOpacity(kPathProgressOpacity);
    m_pathProgress->setGraphicsEffect(fade);
    m_pathProgress->hide();
    m_pathProgress->lower();

    m_pathProgressTimer = new QTimer(this);
    m_pathProgressTimer->setInterval(kProgressTickInterval);
    connect(m_pathProgressTimer, &QTimer::timeout, this, [this] {
        const int value = m_pathProgress->value();
        if (value < kProgressCeiling) {
            const int next = qMin(value + kProgressTickStep, kProgressCeiling);
            m_pathProgress->setValue(next);
        }
    });

    // One animation rather than one per finish, so a folder abandoned partway
    // can stop the previous run instead of it writing into the next bar
    m_pathProgressFill = new QPropertyAnimation(m_pathProgress, "value", this);
    m_pathProgressFill->setDuration(kProgressFinishDuration);
    m_pathProgressFill->setEndValue(100);
    connect(m_pathProgressFill, &QPropertyAnimation::finished,
            this, &MainWindow::stopPathProgress);

    layout->addWidget(m_pathBox, 7);
    layout->addSpacing(3);

    // The crumb bar is marked transparent by the inset call, so the theme gives
    // a plain text field a glass background that a border of our own would
    // override, and focus swaps to solid white since there is no glass for it
    m_searchBox = new QLineEdit;
    m_searchBox->setPlaceholderText(tr("Search"));
    m_searchBox->setMinimumWidth(kMinSearchBoxWidth);
    m_searchBox->setMaximumWidth(kMaxSearchBoxWidth);
    m_searchBox->setFixedHeight(24);
    m_searchBox->setClearButtonEnabled(false);
    // The Win7 glyph comes first, with the standard name as the fallback
    m_searchIcon = m_searchBox->addAction(Aero::themeIcon({"gtk-search", "system-search"}),
                                         QLineEdit::TrailingPosition);
    m_clearSearch = m_searchBox->addAction(Aero::themeIcon({"edit-clear", "window-close"}),
                                          QLineEdit::TrailingPosition);
    m_clearSearch->setToolTip(tr("Clear search (Esc)"));
    connect(m_clearSearch, &QAction::triggered, this, &MainWindow::clearSearch);
    m_dictate = m_searchBox->addAction(Aero::themeIcon({"microphone", "audio-input-microphone", "media-record"}),
                                       QLineEdit::TrailingPosition);
    m_dictate->setToolTip(tr("Dictate into the search box"));
    connect(m_dictate, &QAction::triggered, this, [this] { dictateSearch(); });
    m_searchBox->setToolTip(tr("Filters this folder as you type. Press Enter to "
                               "search subfolders as well. Filters: kind:image, "
                               "ext:pdf, size:>10MB, date:week."));
    m_searchHistory = new QStringListModel(Settings::recentSearches(), this);
    auto *completer = new QCompleter(m_searchHistory, this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setCompletionMode(QCompleter::PopupCompletion);
    m_searchBox->setCompleter(completer);

    updateSearchFont();

    connect(qApp, &QApplication::focusChanged, m_searchBox,
            [this](QWidget *before, QWidget *now) {
        if (before != m_searchBox && now != m_searchBox)
            return;
        if (now == m_searchBox) {
            m_searchBox->setStyleSheet(
                QStringLiteral("QLineEdit { border: 1px solid %1; border-radius: 2px;"
                               " background: %2; color: %3; }")
                    .arg(QLatin1String(Aero::Palette::FocusBorder),
                         QLatin1String(Aero::Palette::Surface),
                         QLatin1String(Aero::Palette::Text)));
        } else {
            // AeroQt's glass stylesheet paints the text white; on this box's
            // light ground that made the typed term invisible once unfocused.
            m_searchBox->setStyleSheet(
                QStringLiteral("QLineEdit { border: 1px solid %1; border-radius: 2px;"
                               " background: %2; color: %3; }")
                    .arg(QLatin1String(Aero::Palette::StripRule),
                         QLatin1String(Aero::Palette::Surface),
                         QLatin1String(Aero::Palette::Text)));
        }
    });

    connect(m_searchBox, &QLineEdit::textChanged, this, [this](const QString &text) {
        updateSearchFont();
        if (isCollectionView()) {
            m_collection->setFilter(text);
            return;
        }
        // The filter words narrow the listing on their own attributes, the
        // remaining words doing the name match, inside search results too
        applySearchFilters(SearchQueryParser::parse(text), currentUrl(), true);
        updateDetailsPane();
        updateListMessage();
    });
    connect(m_searchBox, &QLineEdit::returnPressed, this, &MainWindow::startSearch);

    layout->addWidget(m_searchBox, 3);
}

void MainWindow::finishPathProgress()
{
    // Never shown, the folder having listed inside the delay
    if (!m_pathProgress->isVisible()) {
        stopPathProgress();
        return;
    }
    m_pathProgressTimer->stop();
    m_pathProgressFill->setStartValue(m_pathProgress->value());
    m_pathProgressFill->start();
}

void MainWindow::stopPathProgress()
{
    m_pathProgressFill->stop();
    m_pathProgressTimer->stop();
    m_pathProgress->hide();
    // Emptied on the way out, or the next folder shows the last one's fill
    m_pathProgress->setValue(0);
}

void MainWindow::layoutPathProgress()
{
    if (!m_pathProgress)
        return;
    m_pathProgress->setGeometry(
        m_pathBox->rect().adjusted(kPathProgressInset, kPathProgressInset,
                                   -kPathProgressInset, -kPathProgressInset));
    m_pathProgress->lower();
}

QIcon MainWindow::locationIcon(const QUrl &url) const
{
    if (url == Locations::home())
        return Aero::themeIcon({"go-home", "user-home"});
    if (url == Locations::gallery())
        return Aero::themeIcon({"folder-pictures", "image-x-generic"});
    if (Locations::isComputer(url))
        return Aero::themeIcon({"computer", "computer-laptop"});
    if (Locations::isControlPanel(url))
        return Aero::themeIcon({"preferences-system"});
    if (Locations::isSearch(url))
        return Aero::themeIcon({"system-search", "folder-saved-search"});

    // Prefer the places entry so the glyphs match the pane's, and the lookup
    // matches ancestors too, hence checking the location itself
    KFilePlacesModel *places = m_places->placesModel();
    const QModelIndex index = places->closestItem(url);
    if (index.isValid() && places->url(index).matches(url, QUrl::StripTrailingSlash))
        return places->icon(index);

    return FolderIcons::folder(url, KIO::iconNameForUrl(url));
}

void MainWindow::setControlPanelLayout(bool controlPanel)
{
    if (controlPanel == m_controlPanelLayout)
        return;
    m_controlPanelLayout = controlPanel;

    // Remembered on the way in, the Layout menu that changes them being on the
    // command bar, which cannot be reached while the Control Panel shows
    if (controlPanel) {
        m_navigationPaneWasShown = !m_places->isHidden();
        m_detailsPaneWasShown = !m_details->isHidden();
    }

    m_commandBar->setVisible(!controlPanel);
    m_places->setVisible(!controlPanel && m_navigationPaneWasShown);
    m_details->setVisible(!controlPanel && m_detailsPaneWasShown);
    m_actDetailsPane->setChecked(!m_details->isHidden());
    m_previewPane->setVisible(!controlPanel && m_actPreviewPane->isChecked());

    // Explorer's application icon is the file manager's, so the Control Panel
    // sets its own, and the application's is set back by name rather than
    // with an empty icon, which the title bar reads as "use the application's"
    // but every dialog opened from this window inherits as no icon at all
    if (controlPanel)
        setWindowIcon(Aero::themeIcon({"preferences-system"}));
    else
        setWindowIcon(QApplication::windowIcon());
}

void MainWindow::clearPathLayout()
{
    // Hiding the editor sends FocusOut synchronously.
    m_pathEdit = nullptr;
    m_crumbParts.clear();
    while (QLayoutItem *item = m_pathLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            m_crumbArrows.remove(widget);
            m_crumbLinks.remove(widget);
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
}

void MainWindow::beginPathEdit()
{
    if (m_pathEdit)
        return;

    const QUrl url = currentUrl();
    clearPathLayout();

    // An elevated location edits as the plain path it is, and what the user
    // types goes back through the same worker below
    const bool elevated = url.scheme() == QLatin1String("admin");
    QString editText = url.toString();
    if (url.isLocalFile() || elevated)
        editText = displayPath(url);
    if (Locations::isCollection(url))
        editText = url == Locations::home() ? tr("Home") : tr("Gallery");
    if (Locations::isComputer(url))
        editText = tr("Computer");

    // Spelled out as its trail, the way Win7 shows it and what the field
    // accepts back
    if (Locations::isControlPanel(url)) {
        editText = QStringLiteral("Control Panel");
        const QString page = Locations::controlPanelPage(url);
        if (!page.isEmpty())
            editText += QLatin1Char('/') + page;
    }
    m_pathEdit = new QLineEdit(editText);
    m_pathEdit->setFrame(false);
    Aero::setPointSize(m_pathEdit, 9);
    // Transparent, so the editor looks like the bar rather than sits inside it
    m_pathEdit->setStyleSheet(
        QStringLiteral("QLineEdit { background: transparent; border: none;"
                       " color: %1; }").arg(QLatin1String(Aero::Palette::Text)));
    m_pathLayout->addWidget(m_pathEdit);

    // A filesystem model rather than a completion object, the completer needing
    // a model to pop up from and this one reading a directory only when the
    // typed text reaches it
    auto *fsModel = new QFileSystemModel(m_pathEdit);
    fsModel->setRootPath(QStringLiteral("/"));

    // Files as well as folders, so a typed file path completes and can be
    // opened from the address bar; recent paths stay on the F4 menu above
    // it, where they can be picked whole rather than completed.
    auto fsModelFilter = QDir::Dirs | QDir::Drives | QDir::Files | QDir::NoDotAndDotDot;

    if (m_model->showHiddenFiles())
        fsModelFilter |= QDir::Hidden;

    fsModel->setFilter(fsModelFilter);
    auto *completer = new QCompleter(fsModel, m_pathEdit);
    completer->setCompletionMode(QCompleter::PopupCompletion);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_pathEdit->setCompleter(completer);

    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this] { submitAddress(false); });
    m_pathEdit->setFocus();
    m_pathEdit->selectAll();
}

void MainWindow::submitAddress(bool newTab)
{
    if (!m_pathEdit)
        return;
    const QString text = AddressPath::unquote(m_pathEdit->text());
    if (text.isEmpty()) {
        endPathEdit();
        return;
    }
    if (AddressPath::isWindows(text) && !wslPathTool().isEmpty()) {
        QPointer<QLineEdit> editor = m_pathEdit;
        convertWslPath(this, QStringLiteral("-u"), text, [this, editor, text, newTab](const QString &path) {
            // The user may have pressed Escape or edited the address in the meantime.
            if (!editor || editor != m_pathEdit || AddressPath::unquote(editor->text()) != text)
                return;
            if (!QDir::isAbsolutePath(path)) {
                m_details->showMessage(tr("Cannot open this Windows path in the current distribution."));
                editor->selectAll();
                return;
            }
            openAddress(path, newTab);
        });
        return;
    }
    openAddress(text, newTab);
}

void MainWindow::openAddress(const QString &text, bool newTab)
{
    QUrl target = controlPanelFromTyped(text);
    if (text.compare(tr("Home"), Qt::CaseInsensitive) == 0)
        target = Locations::home();
    else if (text.compare(tr("Gallery"), Qt::CaseInsensitive) == 0)
        target = Locations::gallery();
    else if (text.compare(tr("Computer"), Qt::CaseInsensitive) == 0)
        target = Locations::computer();
    else if (!target.isValid())
        target = AddressPath::resolve(text, currentUrl());

    if (target.isLocalFile()) {
        const QFileInfo info(target.toLocalFile());
        if (info.isFile()) {
            endPathEdit();
            if (newTab) {
                openInNewTab(KIO::upUrl(target), true);
                selectOnArrival({target});
            } else {
                noteFile(target);
                FileOps::openItem(KFileItem(target), this);
            }
            return;
        }
        if (!info.isDir()) {
            m_details->showMessage(tr("Windows can't find '%1'. Check the spelling and try again.").arg(text));
            m_pathEdit->selectAll();
            return;
        }
        // A relative address in the history must still lead to the same
        // location once the user has moved to another folder.
        Settings::addRecentPath(target.toLocalFile());
        if (currentUrl().scheme() == QLatin1String("admin"))
            target.setScheme(QStringLiteral("admin"));
    } else if (target.isValid() && !Locations::isCollection(target) && !Locations::isComputer(target)) {
        Settings::addRecentPath(Locations::isControlPanel(target) ? text : target.toDisplayString());
    }

    if (newTab) {
        endPathEdit();
        openInNewTab(target, true);
    } else if (target.isValid() && !target.matches(currentUrl(), QUrl::StripTrailingSlash)) {
        navigateTo(target);
    } else {
        endPathEdit();
    }
}

void MainWindow::addPathActions(QMenu &menu, const QUrl &url, bool includeLocal)
{
    if (!url.isLocalFile())
        return;
    const auto path = url.adjusted(QUrl::StripTrailingSlash).toLocalFile();
    if (includeLocal) {
        menu.addAction(tr("Copy folder path"), this, [path] {
            QApplication::clipboard()->setText(path);
        });
    }
    if (!wslPathTool().isEmpty()) {
        menu.addAction(tr("Copy as Windows path"), this, [this, path] {
            convertWslPath(this, QStringLiteral("-w"), path, [this](const QString &windows) {
                if (windows.isEmpty())
                    m_details->showMessage(tr("Could not convert this path for Windows."));
                else
                    QApplication::clipboard()->setText(windows);
            });
        });
    }
}

void MainWindow::endPathEdit()
{
    if (!m_pathEdit)
        return;
    setCrumbTrail(currentUrl());
}

void MainWindow::setCrumbTrail(const QUrl &url)
{
    clearPathLayout();

    // The empty ground around the trail is the current folder, for drops
    // and for the Alt gesture alike.
    if (QWidget *area = m_pathLayout->parentWidget()) {
        m_crumbLinks.insert(area, url);
        area->setAcceptDrops(true);
    }

    // Each arrow drops the children of the crumb to its left, so it is
    // registered against that crumb, and the first one lists the places instead
    const auto addArrow = [this](const QUrl &parent) {
        const QColor arrowColor = Aero::Palette::rgb(Aero::Palette::CrumbArrow);
        auto *arrow = new Aero::LinkLabel;
        // Keep the small triangle centered in an easy-to-click menu target.
        arrow->setPixmap(Aero::arrowPixmap(Qt::RightArrow, arrowColor, 7));
        arrow->setContentsMargins(3, 0, 3, 0);
        arrow->setAlignment(Qt::AlignCenter);
        arrow->setAccessibleName(parent.isValid() ? tr("Show subfolders") : tr("Show locations"));
        m_crumbArrows.insert(arrow, parent);
        connect(arrow, &Aero::LinkLabel::clicked, this,
                [this, arrow] { showCrumbMenu(arrow); });
        m_pathLayout->addWidget(arrow);
        return arrow;
    };

    auto *icon = new QLabel;
    icon->setPixmap(locationIcon(url).pixmap(16, 16));
    // The leading icon stands for the current folder too
    m_crumbLinks.insert(icon, url);
    icon->setAcceptDrops(true);
    m_pathLayout->addWidget(icon);
    addArrow(QUrl());

    // Intermediate segments are links and the last is plain text
    const QList<Crumb> crumbs = crumbsFor(url);
    for (int i = 0; i < crumbs.size(); ++i) {
        const Crumb &crumb = crumbs.at(i);

        const bool isLast = (i == crumbs.size() - 1);
        if (isLast) {
            auto *label = Aero::label(crumb.label);
            label->setTextFormat(Qt::PlainText);
            label->setToolTip(crumb.label.toHtmlEscaped());
            // The current crumb is a link for the Alt gesture and for
            // drops, though a plain click on it still edits the path
            m_crumbLinks.insert(label, crumb.target);
            label->setAcceptDrops(true);
            m_pathLayout->addWidget(label);
            auto *arrow = Locations::isCollection(crumb.target) ? nullptr : addArrow(crumb.target);
            m_crumbParts.append({crumb, label, arrow});
            continue;
        }

        auto *link = new Aero::LinkLabel(crumb.label);
        link->setTextFormat(Qt::PlainText);
        link->setColors(Aero::Palette::Text, Aero::Palette::CrumbHover);
        link->setUnderlineOnHover(true);
        const QUrl target = crumb.target;
        // Every crumb is registered, local or not, so the Alt gesture,
        // modifier clicks and drops find it; the drop handler itself
        // still refuses the non-local targets.
        m_crumbLinks.insert(link, target);
        link->setAcceptDrops(true);
        if (target.isLocalFile())
            link->setToolTip(target.toLocalFile());
        connect(link, &Aero::LinkLabel::clicked, this,
                [this, target] { navigateTo(target); });
        m_pathLayout->addWidget(link);
        m_crumbParts.append({crumb, link, addArrow(target)});
    }

    m_pathLayout->addStretch();
    fitCrumbTrail();
}

void MainWindow::fitCrumbTrail()
{
    if (m_crumbParts.isEmpty())
        return;
    // Leave the location icon and leading menu in place. Keep the longest
    // contiguous suffix that fits, without shrinking each parent to a letter.
    const int gap = m_pathLayout->spacing();
    const auto margins = m_pathLayout->contentsMargins();
    int room = m_pathLayout->parentWidget()->width() - margins.left() - margins.right()
        - m_pathLayout->itemAt(0)->widget()->sizeHint().width()
        - m_pathLayout->itemAt(1)->widget()->sizeHint().width() - 2 * gap;
    for (int i = int(m_crumbParts.size()) - 1; i >= 0; --i) {
        const auto &part = m_crumbParts.at(i);
        const bool last = i == m_crumbParts.size() - 1;
        if (part.arrow)
            room -= part.arrow->sizeHint().width() + gap;
        if (last)
            part.label->setText(part.label->fontMetrics().elidedText(
                part.crumb.label, Qt::ElideMiddle, qMax(0, room - 2)));
        room -= part.label->sizeHint().width();
        const bool show = last || room >= 0;
        part.label->setVisible(show);
        if (part.arrow)
            part.arrow->setVisible(show);
        room -= gap;
    }
}

void MainWindow::showCrumbMenu(QLabel *arrow)
{
    const QUrl parent = m_crumbArrows.value(arrow);
    QMenu menu(this);

    if (!parent.isValid()) {
        // Parents hidden to make room for the current folder, nearest first.
        for (auto it = m_crumbParts.crbegin(); it != m_crumbParts.crend(); ++it) {
            if (!it->label->isHidden())
                continue;
            const auto target = it->crumb.target;
            if (Locations::isComputer(target))
                continue; // already in the places menu
            QString label = it->crumb.label;
            label.replace(QLatin1Char('&'), QStringLiteral("&&"));
            menu.addAction(locationIcon(target), label, this, [this, target] { navigateTo(target); });
        }
        if (!menu.isEmpty())
            menu.addSeparator();
        // The leading arrow lists the places
        menu.addAction(locationIcon(Locations::home()), tr("Home"),
                       this, [this] { navigateTo(Locations::home()); });
        menu.addAction(locationIcon(Locations::gallery()), tr("Gallery"),
                       this, [this] { navigateTo(Locations::gallery()); });
        menu.addAction(Aero::themeIcon({"computer", "computer-laptop"}), tr("Computer"),
                       this, [this] { navigateTo(Locations::computer()); });
        if (Settings::appMode() != Settings::AppMode::ExplorerOnly) {
            menu.addAction(Aero::themeIcon({"preferences-system"}), tr("Control Panel"),
                           this, [this] { navigateTo(Locations::controlPanel()); });
        }
        menu.addSeparator();
        KFilePlacesModel *places = m_places->placesModel();
        for (int row = 0; row < places->rowCount(); ++row) {
            const QModelIndex index = places->index(row, 0);
            if (places->isHidden(index) || places->setupNeeded(index))
                continue;
            const QUrl url = places->url(index);
            menu.addAction(places->icon(index), DriveLabel::forPlace(places, index),
                           this, [this, url] { navigateTo(url); });
        }
    } else if (Locations::isComputer(parent)) {
        for (int row = 0; row < m_computerModel->rowCount(); ++row) {
            const QModelIndex index = m_computerModel->index(row, ComputerModel::Name);
            const QUrl url = index.data(ComputerModel::UrlRole).toUrl();
            if (!url.isValid())
                continue;
            menu.addAction(qvariant_cast<QIcon>(index.data(Qt::DecorationRole)),
                           index.data(Qt::DisplayRole).toString(), this,
                           [this, url] { navigateTo(url); });
        }
    } else if (Locations::isControlPanel(parent)) {
        // Only the home page lists what is under it, the categories, and the
        // one on show is ticked as a folder on the current path is
        if (Locations::controlPanelPage(parent).isEmpty()) {
            const QString here = Locations::controlPanelPage(currentUrl());
            for (const QString &category : ControlPanel::View::categories()) {
                const QUrl url = Locations::controlPanel(category);
                QAction *action = menu.addAction(
                    ControlPanel::View::displayName(category), this,
                    [this, url] { navigateTo(url); });

                const bool onCurrentPath = here == category
                    || here.startsWith(category + QLatin1Char('/'));
                action->setCheckable(true);
                action->setChecked(onCurrentPath);
            }
        }
    } else if (parent.isLocalFile()) {
        const bool showHidden = m_model->showHiddenFiles();
        QDir::Filters filters = QDir::Dirs | QDir::NoDotAndDotDot;
        if (showHidden)
            filters |= QDir::Hidden;

        auto *popup = new QMenu(this);
        popup->setAttribute(Qt::WA_DeleteOnClose);
        popup->addAction(tr("Loading..."))->setEnabled(false);
        auto *watcher = new QFutureWatcher<QFileInfoList>(popup);
        connect(watcher, &QFutureWatcher<QFileInfoList>::finished, popup, [this, popup, watcher] {
            const auto entries = watcher->result();
            watcher->deleteLater();
            popup->clear();
            const QString here = QDir::cleanPath(currentUrl().toLocalFile());
            const QIcon icon = FolderIcons::folder();
            const auto fill = [this, entries, here, icon](auto self, QMenu *page, int offset) -> void {
                const int end = std::min(offset + kMaxCrumbMenuEntries, int(entries.size()));
                for (int i = offset; i < end; ++i) {
                    const auto &entry = entries.at(i);
                    const QString path = entry.absoluteFilePath();
                    const QUrl url = QUrl::fromLocalFile(path);
                    QString label = Branding::displayName(url, entry.fileName());
                    label.replace(QLatin1Char('&'), QStringLiteral("&&"));
                    auto *action = page->addAction(icon, label, this, [this, url] { navigateTo(url); });
                    // Match complete path segments, including ancestors.
                    action->setCheckable(true);
                    action->setChecked(here == path || here.startsWith(path + QLatin1Char('/')));
                }
                if (end < entries.size()) {
                    auto *more = page->addMenu(tr("More folders..."));
                    connect(more, &QMenu::aboutToShow, more, [self, more, end] {
                        self(self, more, end);
                    }, Qt::SingleShotConnection);
                }
            };
            fill(fill, popup, 0);
            if (entries.isEmpty())
                popup->addAction(tr("No folders available"))->setEnabled(false);
            popup->adjustSize();
        });
        popup->popup(arrow->mapToGlobal(QPoint(0, arrow->height())));
        watcher->setFuture(QtConcurrent::run([parent, filters, showHidden] {
            QDir dir(parent.toLocalFile());
            auto entries = dir.entryInfoList(filters, QDir::Name | QDir::LocaleAware | QDir::IgnoreCase);
            if (!showHidden)
                entries.removeIf([](const QFileInfo &entry) {
                    return Branding::isSystemFolder(entry.absoluteFilePath());
                });
            return entries;
        }));
        return;
    }

    if (menu.isEmpty())
        return;
    menu.exec(arrow->mapToGlobal(QPoint(0, arrow->height())));
}

QWidget *MainWindow::buildCommandBar()
{
    Aero::Strip *bar = Aero::commandBar(Explorer::Art::CommandBar);
    QHBoxLayout *row = bar->row();
    row->setSpacing(3);

    auto *organizeButton = new Aero::MenuButton(tr("Organize"));
    auto *organizeMenu = new QMenu(organizeButton);
    organizeButton->setMenu(organizeMenu);
    row->addWidget(organizeButton);

    m_computerCommands = new QWidget;
    auto *computerRow = new QHBoxLayout(m_computerCommands);
    computerRow->setContentsMargins(0, 0, 0, 0);
    computerRow->setSpacing(3);
    computerRow->addWidget(commandButton(m_actSystemProperties, Qt::ToolButtonTextOnly));
    computerRow->addWidget(commandButton(m_actMapDrive, Qt::ToolButtonTextOnly));
    computerRow->addWidget(commandButton(m_actOpenControlPanel, Qt::ToolButtonTextOnly));
    row->addWidget(m_computerCommands);

    m_fileCommands = new QWidget;
    auto *fileRow = new QHBoxLayout(m_fileCommands);
    fileRow->setContentsMargins(0, 0, 0, 0);
    fileRow->setSpacing(3);
    row->addWidget(m_fileCommands);
    m_revealButton = commandButton(m_actReveal, Qt::ToolButtonTextOnly);
    row->addWidget(m_revealButton);

    auto *shareButton = new Aero::MenuButton(tr("Share with"));
    auto *shareMenu = new QMenu(shareButton);
    shareButton->setMenu(shareMenu);
    connect(shareMenu, &QMenu::aboutToShow, this, [this, shareMenu] {
        clearHeaderMenu(*shareMenu);
        const QList<KFileItem> items = selectedItems();
        if (items.isEmpty())
            return;
        m_itemActions->setItemListProperties(KFileItemListProperties(KFileItemList(items)));
        m_itemActions->addActionsTo(shareMenu);
        if (std::none_of(items.begin(), items.end(), [](const KFileItem &item) { return item.isDir(); }))
            RemoteFiles::addActions(*shareMenu, this, selectedUrls());
        if (shareMenu->isEmpty())
            shareMenu->addAction(tr("No sharing services are installed."))->setEnabled(false);
    });
    fileRow->addWidget(shareButton);
    m_shareButton = shareButton;

    auto *newButton = new Aero::MenuButton(tr("New"));
    newButton->setMenu(m_newFileMenu->menu());
    connect(m_newFileMenu->menu(), &QMenu::aboutToShow, this, [this] {
        m_newFileMenu->setWorkingDirectory(operationFolder());
        m_newFileMenu->checkUpToDate();
    });
    fileRow->addWidget(newButton);
    m_newButton = newButton;
    fileRow->addWidget(commandButton(m_actNewFolder, Qt::ToolButtonTextOnly));

    // File operations live in Organize, the context menu and their shortcuts.
    m_actCut->setIcon(Aero::themeIcon({"edit-cut"}));
    m_actCopy->setIcon(Aero::themeIcon({"edit-copy"}));
    m_actPaste->setIcon(Aero::themeIcon({"edit-paste"}));
    m_actRename->setIcon(Aero::themeIcon({"document-edit", "edit-rename"}));
    m_actDelete->setIcon(Aero::themeIcon({"edit-delete", "user-trash"}));

    row->addStretch(1);

    auto *sortButton = new Aero::MenuButton(tr("Sort by"));
    m_sortButton = sortButton;
    auto *sortMenu = new QMenu(sortButton);
    connect(sortMenu, &QMenu::aboutToShow, this, [this, sortMenu] {
        clearHeaderMenu(*sortMenu);
        buildSortMenu(*sortMenu);
        if (!isComputerView()) {
            sortMenu->addSeparator();
            QMenu *group = sortMenu->addMenu(tr("Group by"));
            group->addActions(m_groupGroup->actions());
        }
    });
    sortButton->setMenu(sortMenu);
    row->addWidget(sortButton);

    auto *viewButton = new Aero::MenuButton(tr("Change your view"));
    m_viewButton = viewButton;
    viewButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    viewButton->setAccessibleName(viewButton->text());
    viewButton->setToolTip(viewButton->text());
    viewButton->setIcon(Aero::themeIcon({"view-list-details", "view-list-text"}));
    auto *viewMenu = new QMenu(viewButton);
    viewMenu->addActions(m_viewModeGroup->actions());
    viewButton->setMenu(viewMenu);
    row->addWidget(viewButton);

    auto *help = new QAction(Aero::themeIcon({"help-contents", "system-help"}), tr("Help"), this);
    help->setShortcut(QKeySequence(Qt::Key_F1));
    addAction(help);
    connect(help, &QAction::triggered, this, &MainWindow::showAboutDialog);
    connect(organizeMenu, &QMenu::aboutToShow, this, [this, organizeMenu, help] {
        clearHeaderMenu(*organizeMenu);
        buildContextualCommands(*organizeMenu);
        if (!organizeMenu->isEmpty())
            organizeMenu->addSeparator();
        if (!isComputerView() && !isCollectionView()) {
            organizeMenu->addActions({m_actCut, m_actCopy, m_actPaste, m_actRename, m_actDelete});
            organizeMenu->addSeparator();
        } else if (isCollectionView()) {
            organizeMenu->addActions({m_actCopy, m_actCopyPath, m_actReveal});
            organizeMenu->addSeparator();
        }
        if (!isTrashView() && !selectedItems().isEmpty())
            addTransferMenus(*organizeMenu, selectedUrls(), !isCollectionView());
        organizeMenu->addAction(m_actUndo);
        if (m_actRedo)
            organizeMenu->addAction(m_actRedo);
        organizeMenu->addAction(m_actSelectAll);
        organizeMenu->addAction(m_actInvertSelection);
        organizeMenu->addSeparator();

        QMenu *layout = organizeMenu->addMenu(tr("Layout"));
        auto *menus = layout->addAction(tr("Menu bar"), this,
                                         [this](bool on) { menuBar()->setVisible(on); });
        menus->setCheckable(true);
        menus->setChecked(!menuBar()->isHidden());
        auto *navigation = layout->addAction(tr("Navigation pane"), this,
                                             [this](bool on) { m_places->setVisible(on); });
        navigation->setCheckable(true);
        navigation->setChecked(!m_places->isHidden());
        layout->addAction(m_actPreviewPane);
        layout->addAction(m_actDetailsPane);

        organizeMenu->addAction(m_actOptions);
        organizeMenu->addAction(m_actProperties);
        organizeMenu->addSeparator();
        organizeMenu->addAction(help);
        organizeMenu->addAction(m_actClose);
    });

    auto *separator = new QFrame;
    separator->setFrameShape(QFrame::VLine);
    separator->setFrameShadow(QFrame::Sunken);
    separator->setFixedHeight(17);
    row->addWidget(separator);
    m_actPreviewPane->setIcon(Aero::themeIcon({"view-preview", "view-right-new", "sidebar-show"}));
    m_actPreviewPane->setToolTip(tr("Show or hide the preview pane (Alt+P)"));
    row->addWidget(commandButton(m_actPreviewPane, Qt::ToolButtonIconOnly));
    row->addWidget(commandButton(help, Qt::ToolButtonIconOnly));
    return bar;
}

void MainWindow::buildContextualCommands(QMenu &menu)
{
    if (isComputerView()) {
        menu.addAction(m_actSystemProperties);

        // Whichever software manager is installed, Discover first as the one
        // that ships with Plasma
        menu.addAction(tr("Uninstall or change a program"), this, [this] {
            if (Settings::appMode() == Settings::AppMode::ExplorerOnly) {
                              openSystemApplication({QStringLiteral("org.kde.discover"),
                                     QStringLiteral("org.manjaro.pamac.manager"),
                                     QStringLiteral("octopi")});
                return;
            }
            const QString page = ControlPanel::PageRegistry::pathFor(
                ControlPanel::PageId::ProgramsFeatures);
            navigateTo(Locations::controlPanel(page));
        });

        menu.addAction(m_actMapDrive);
        menu.addAction(m_actConnectDrives);

        menu.addAction(m_actOpenControlPanel);
        return;
    }

    const QList<KFileItem> selection = selectedItems();
    if (isTrashView()) {
        if (m_actRestore->isEnabled())
            menu.addAction(m_actRestore);
        else if (m_actRestoreAll->isEnabled())
            menu.addAction(m_actRestoreAll);
        menu.addAction(m_actEmptyTrash);
        return;
    }

    if (m_actEmptyTrash->isEnabled())
        menu.addAction(m_actEmptyTrash);
    if (selection.isEmpty())
        return;

    menu.addAction(m_actOpen);

    if (selection.size() == 1 && Archives::isBrowsable(selection.first()))
        menu.addAction(m_actExtract);

    // Files only, a folder having exactly one thing that opens it
    const bool anyFiles = std::any_of(selection.cbegin(), selection.cend(),
                                      [](const KFileItem &item) { return !item.isDir(); });
    if (anyFiles) {
        QMenu *openWithMenu = menu.addMenu(tr("Open with"));
        connect(openWithMenu, &QMenu::aboutToShow, this, [this, openWithMenu] {
            openWithMenu->clear();
            const QList<KFileItem> items = selectedItems();
            if (items.isEmpty())
                return;
            m_itemActions->setItemListProperties(
                KFileItemListProperties(KFileItemList(items)));
            m_itemActions->insertOpenWithActionsTo(nullptr, openWithMenu, {});
        });
    }
}

QWidget *MainWindow::buildSearchAgainBar()
{
    // The ways to widen a search, and without them a content search cannot be
    // reached at all, the search box having nowhere to express a scope
    m_searchAgainBar = new QWidget;
    m_searchAgainBar->setObjectName(QStringLiteral("searchAgainBar"));
    m_searchAgainBar->setStyleSheet(
        Aero::panelSheet(m_searchAgainBar->objectName(), Aero::Palette::StripSurface,
                         Qt::BottomEdge, Aero::Palette::StripRule));
    m_searchAgainBar->hide();

    auto *row = new QHBoxLayout(m_searchAgainBar);
    row->setContentsMargins(10, 4, 10, 4);
    row->setSpacing(12);

    row->addWidget(Aero::bodyLabel(tr("Search again in:")));

    const auto link = [this, row](const QString &text, bool contents,
                                  bool wholeMachine) {
        auto *label = qobject_cast<Aero::LinkLabel *>(Aero::bodyLabel(text, true));
        connect(label, &Aero::LinkLabel::clicked, this,
                [this, contents, wholeMachine] { searchAgain(contents, wholeMachine); });
        row->addWidget(label);
        return label;
    };

    link(tr("Computer"), false, true);
    link(tr("File Contents (scan)"), true, false);
    if (KProtocolInfo::isKnownProtocol(QStringLiteral("baloosearch"))) {
        auto *indexed = new Aero::LinkLabel(tr("Index only"));
        indexed->setToolTip(tr("Fast results from Baloo. Files outside the current index are omitted."));
        connect(indexed, &Aero::LinkLabel::clicked, this, [this] {
            const auto url = currentUrl();
            navigateToSearch(Locations::searchTerm(url), Locations::searchFolder(url), true, true);
        });
        row->addWidget(indexed);
    }
    row->addStretch(1);

    return m_searchAgainBar;
}

void MainWindow::updateSearchAgainBar()
{
    const QUrl url = currentUrl();
    // Only a search worker (the walker or the index) can widen the scope
    m_searchAgainBar->setVisible(
        Locations::isSearch(url)
        && (KProtocolInfo::isKnownProtocol(QStringLiteral("filenamesearch"))
            || KProtocolInfo::isKnownProtocol(QStringLiteral("baloosearch"))));
}

void MainWindow::searchAgain(bool contents, bool wholeMachine)
{
    const QUrl url = currentUrl();
    if (!Locations::isSearch(url))
        return;

    const QString term = Locations::searchTerm(url);
    if (term.isEmpty())
        return;

    // Win7's computer scope is the whole machine, so the filesystem root
    const QUrl folder = wholeMachine ? QUrl::fromLocalFile(QStringLiteral("/"))
                                     : Locations::searchFolder(url);
    navigateToSearch(term, folder, contents);
}

QWidget *MainWindow::buildNotificationBar()
{
    m_notification = new KMessageWidget;
    m_notification->setPosition(KMessageWidget::Header);
    m_notification->hide();

    // The strip carries no policy, only reporting the click, and which dialog
    // that means is decided here
    connect(m_notification, &KMessageWidget::linkActivated, this,
            [this](const QString &link) {
        if (link == QLatin1String("admin-warning"))
            AccessDialogs::showAdministratorWarning(this);
        else if (link == QLatin1String("mount-dlg"))
            showMountDialog();
    });
    // A button rather than a link, which is how the strip offers a fix
    m_changeModeAction = new QAction(tr("Change setting..."), m_notification);
    connect(m_changeModeAction, &QAction::triggered, this, [this] {
        showOptionsDialog(OptionsDialog::Tab::General);
    });

    // Dismissing the drives notice hides it for the rest of the session, where
    // a mode notice only ever explained the one page anyway
    connect(m_notification, &KMessageWidget::hideAnimationFinished, this, [this] {
        if (m_notice == Notice::UnmountedDrives)
            m_notificationDismissed = true;
        m_modeRedirected = false;
    });

    return m_notification;
}

MainWindow::Notice MainWindow::pendingNotice() const
{
    // Only one strip, and the administrator warning outranks the drives notice
    if (currentUrl().scheme() == QLatin1String("admin"))
        return Notice::Administrator;

    // Only in the mode that turned the request away, since Apply may have
    // changed it since
    if (m_modeRedirected) {
        const Settings::AppMode mode = Settings::appMode();
        if (mode == Settings::AppMode::ControlPanelOnly)
            return Notice::ControlPanelOnly;
        if (mode == Settings::AppMode::ExplorerOnly)
            return Notice::ControlPanelOff;
    }

    if (isComputerView() && !m_notificationDismissed
        && Settings::notifyUnmountedDrives()
        && m_computerModel->unmountedCount() > 0) {
        return Notice::UnmountedDrives;
    }

    return Notice::None;
}

void MainWindow::updateNotification()
{
    if (!m_notification)
        return;

    m_notice = pendingNotice();

    // Only the mode notices have a button, and it is put back for them below
    m_notification->clearActions();

    if (m_notice == Notice::None) {
        // At once rather than animated, the end of the animation counting as
        // the user dismissing it
        m_notification->hide();
        return;
    }

    // The drives and mode notices can be waved away, where the administrator
    // one stays for as long as it is true
    if (m_notice == Notice::Administrator) {
        m_notification->setText(
            tr("You're navigating as an administrator, be careful. "
               "<a href=\"admin-warning\">Click for information...</a>"));
        m_notification->setCloseButtonVisible(false);
    } else if (m_notice == Notice::ControlPanelOnly) {
        m_notification->setText(
            tr("Control Panel only mode is on, so files and folders can't be "
               "opened."));
        m_notification->setCloseButtonVisible(true);
        m_notification->addAction(m_changeModeAction);
    } else if (m_notice == Notice::ControlPanelOff) {
        m_notification->setText(tr("The Control Panel is turned off."));
        m_notification->setCloseButtonVisible(true);
        m_notification->addAction(m_changeModeAction);
    } else {
        m_notification->setText(unmountedDrivesNotice(m_computerModel->unmountedCount()));
        m_notification->setCloseButtonVisible(true);
    }
    m_notification->animatedShow();
}

// Windows counts the drives it found rather than saying some
QString MainWindow::unmountedDrivesNotice(int hidden)
{
    if (hidden == 1) {
        return tr("A drive is connected to your computer but is not mounted. "
                  "<a href=\"mount-dlg\">Click to change...</a>");
    }
    return tr("%1 drives are connected to your computer but are not mounted. "
              "<a href=\"mount-dlg\">Click to change...</a>").arg(hidden);
}

QWidget *MainWindow::buildBody()
{
    m_splitter = new QSplitter(Qt::Horizontal);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(1);

    m_splitter->addWidget(m_places);

    m_fileView = new FileView(m_model);
    connect(m_fileView, &FileView::activated, this, &MainWindow::activateIndex);
    connect(m_fileView, &FileView::middleClicked, this,
            [this](const QModelIndex &index, Qt::KeyboardModifiers modifiers) {
        const KFileItem item = m_model->itemForIndex(index);
        if (item.isNull())
            return;
        // Folders and archives open in a new tab; a file opens in its
        // default program, as a middle click does in Explorer and Windows 11.
        if (item.isDir() || Archives::urlFor(item).isValid())
            openInNewTabs({item}, modifiers.testFlag(Qt::ShiftModifier));
        else
            FileOps::openItem(item, this);
    });
    connect(m_fileView, &FileView::contextMenuRequested,
            this, &MainWindow::showContextMenu);
    connect(m_fileView, &FileView::selectionChanged, this, [this] {
        if (isCollectionView())
            return;
        invalidateSelection();
        updateDetailsPane();
        updateActionStates();
        if (m_previewPane->isVisible())
            m_previewPane->setItems(selectedItems());
    });
    connect(m_fileView, &FileView::renameRequested, this, &MainWindow::applyRename);
    connect(m_fileView, &FileView::dropped, this, &MainWindow::handleDrop);
    // Silent, the drag still being in progress and the navigation sound
    // belonging to something the user has finished doing
    connect(m_fileView, &FileView::springLoaded, this, [this](const QUrl &folder) {
        if (folder.isValid() && !folder.matches(currentUrl(), QUrl::StripTrailingSlash)) {
            pushHistory(folder);
            showLocation(folder);
        }
    });
    connect(m_fileView, &FileView::viewModeChanged, this,
            [this](Settings::ViewMode mode) {
        for (QAction *action : m_viewModeGroup->actions())
            action->setChecked(action->data().toInt() == int(mode));
    });
    connect(m_fileView, &FileView::groupColumnChanged, this, [this](int column) {
        // Also fires when picking an icon mode dropped the grouping, hence the
        // menu following the view rather than the other way round
        for (QAction *action : m_groupGroup->actions())
            action->setChecked(action->data().toInt() == column);
    });
    connect(&FileOps::GLOBAL_RENAME_CONTEXT, &FileOps::GlobalRenameContext::finishRename,
            this, [this](const QUrl &newUrl) {
        selectRenamed({newUrl});
    });
    connect(&FileOps::GLOBAL_RENAME_CONTEXT, &FileOps::GlobalRenameContext::finishRenameBatch,
            this, &MainWindow::selectRenamed);
    connect(m_model, &DirectoryModel::itemsRenamed,
            this, &MainWindow::selectRenamedIfListed);

    m_computerView = new ComputerView(m_computerModel);
    connect(m_computerView, &ComputerView::urlActivated, this, &MainWindow::navigateTo);
    connect(m_computerView, &ComputerView::selectionChanged,
            this, &MainWindow::updateDetailsPane);
    connect(m_computerView, &ComputerView::contextMenuRequested,
            this, &MainWindow::showComputerContextMenu);
    connect(m_computerView, &ComputerView::viewModeChanged, this,
            [this](Settings::ViewMode mode) {
        for (QAction *action : m_viewModeGroup->actions())
            action->setChecked(action->data().toInt() == int(mode));
    });

    m_controlPanelView = new ControlPanel::View;
    // The view only asks and the window decides, so going to a page records
    // history and plays the sound like any other navigation
    connect(m_controlPanelView, &ControlPanel::View::pathRequested, this,
            [this](const QString &page) {
        navigateTo(Locations::controlPanel(page));
    });
    connect(m_controlPanelView, &ControlPanel::View::backRequested,
            this, &MainWindow::goBack);
    connect(m_controlPanelView, &ControlPanel::View::folderOptionsRequested, this,
            [this](const QString &tab) {
        OptionsDialog::Tab which = OptionsDialog::Tab::General;
        if (tab == QLatin1String("view"))
            which = OptionsDialog::Tab::View;
        showOptionsDialog(which);
    });
    // A branding change renames pages, so the crumbs and title are redrawn too
    connect(m_controlPanelView, &ControlPanel::View::reloadRequested, this, [] {
        // The setting is the whole program's, folder names included
        for (MainWindow *window : std::as_const(g_windows))
            window->refreshBranding();
    });

    m_listPage = new QWidget;
    m_listPage->setObjectName(QStringLiteral("fileListPage"));
    m_listPage->setStyleSheet(Aero::panelSheet(m_listPage->objectName(), Aero::Palette::Surface));
    auto *listLayout = new QHBoxLayout(m_listPage);
    listLayout->setContentsMargins(kListLeftMargin, 0, 0, 0);
    listLayout->setSpacing(0);
    listLayout->addWidget(m_fileView);

    m_loadingPage = new QWidget;
    m_loadingPage->setObjectName(QStringLiteral("loadingPage"));
    m_loadingPage->setStyleSheet(Aero::panelSheet(m_loadingPage->objectName(), Aero::Palette::Surface));
    auto *loadingLayout = new QVBoxLayout(m_loadingPage);
    loadingLayout->setContentsMargins(0, 0, 0, 0);
    loadingLayout->addSpacing(20);
    m_loadingLabel = Aero::label(tr("Working on it..."), 9);
    loadingLayout->addWidget(m_loadingLabel, 0, Qt::AlignHCenter);
    loadingLayout->addStretch(1);

    m_stack = new QStackedWidget;
    m_stack->addWidget(m_listPage);
    m_stack->addWidget(m_computerView);
    m_stack->addWidget(m_loadingPage);
    m_stack->addWidget(m_controlPanelView);
    m_splitter->addWidget(m_stack);

    // In the splitter rather than floating over the list, so its edge resizes
    // the file list as the navigation pane's does
    m_previewPane = new PreviewPane;
    m_previewPane->hide();
    m_splitter->addWidget(m_previewPane);

    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setStretchFactor(2, 0);
    m_splitter->setSizes({190, 750, 250});

    return m_splitter;
}

bool MainWindow::handleItemMouse(QObject *watched, QMouseEvent *mouse)
{
    const bool left = mouse->button() == Qt::LeftButton;
    const bool middle = mouse->button() == Qt::MiddleButton;
    if (mouse->type() == QEvent::MouseButtonRelease) {
        if (!left)
            return false;
        // A release anywhere else, or an old one, ends the matching: the
        // slot never survives into an unrelated click.
        const bool matches = m_skipItemRelease.data() == watched
            && QDateTime::currentMSecsSinceEpoch() - m_skipItemReleaseAt < 30000;
        m_skipItemRelease.clear();
        if (!matches)
            return false;
        return true;
    }

    // A press on some other widget abandons any release still owed.
    if (left && m_skipItemRelease.data() && m_skipItemRelease.data() != watched)
        m_skipItemRelease.clear();

    const bool twice = mouse->type() == QEvent::MouseButtonDblClick;
    // Alt is a flag, not an exact match: Alt+Shift, Alt+Ctrl and AltGr all
    // mean Properties, as they do in Explorer.
    const bool properties = left && mouse->modifiers().testFlag(Qt::AltModifier);
    const bool separate = left && twice && !properties
        && mouse->modifiers().testFlag(Qt::ShiftModifier);
    if (left && m_skipItemRelease.data() == watched)
        m_skipItemRelease.clear();
    auto *widget = qobject_cast<QWidget *>(watched);
    if (!widget || widget->window() != this)
        return false;

    const auto skipRelease = [this, widget] {
        m_skipItemRelease = widget;
        m_skipItemReleaseAt = QDateTime::currentMSecsSinceEpoch();
    };

    // Consume both halves of an Alt click. A single-click opener would
    // otherwise navigate away before the double-click reached this window.
    // The chevrons and the address bar's empty ground report on the folder
    // to their left or the current folder, as the crumbs do.
    const QUrl parent = m_crumbLinks.value(watched);
    const QUrl arrowParent = m_crumbArrows.value(watched);
    const bool onArrow = m_crumbArrows.contains(watched);
    const bool inPathBox = m_pathBox && (widget == m_pathBox
                                         || m_pathBox->isAncestorOf(widget));
    if (properties && (parent.isValid() || onArrow || inPathBox)) {
        skipRelease();
        if (twice) {
            const QUrl target = parent.isValid() ? parent
                                : onArrow ? arrowParent : currentUrl();
            if (Locations::isComputer(target))
                m_actSystemProperties->trigger();
            else if (const auto item = propertiesItemFor(target))
                FileOps::showProperties({*item}, this);
        }
        return true;
    }

    // Ctrl+click a crumb opens it in a new tab, Shift+click in a new
    // window, taken here so the crumb's own click signal never also
    // navigates in this tab. Both halves are consumed: the press is
    // dropped and the release is swallowed by the slot.
    if (!properties && left && parent.isValid()
        && mouse->type() == QEvent::MouseButtonPress) {
        const bool ctrl = mouse->modifiers().testFlag(Qt::ControlModifier);
        const bool shift = mouse->modifiers().testFlag(Qt::ShiftModifier);
        if (ctrl != shift) {
            skipRelease();
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (!(parent == m_lastCrumbTarget && now - m_lastCrumbAt < 400)) {
                if (ctrl)
                    openInNewTab(parent, true);
                else
                    openNewWindow(parent);
                m_lastCrumbTarget = parent;
                m_lastCrumbAt = now;
            }
            return true;
        }
    }
    if (separate && parent.isValid()) {
        // Shift+double-click a crumb: one new window, the first click's
        // having been taken above already.
        skipRelease();
        return true;
    }
    if (!properties && !separate && !(middle && !twice))
        return false;

    auto *view = qobject_cast<QAbstractItemView *>(widget->parentWidget());
    if (!view || view->viewport() != widget)
        return false;
    const bool drive = m_computerView->isAncestorOf(view);
    const bool collection = m_collection && m_collection->isAncestorOf(view);
    const bool files = view == m_fileView->currentView();
    if ((!drive && !collection && !files) || (files && middle))
        return false; // FileView already handles middle-clicks, including groups.
    const auto hit = view->indexAt(mouse->position().toPoint()).siblingAtColumn(0);
    if (!hit.isValid() || !(hit.flags() & Qt::ItemIsSelectable)) {
        // An Alt press on a group heading or on empty ground is consumed
        // rather than falling through to expand the heading or clear the
        // selection with a rubber band.
        if (properties) {
            skipRelease();
            return true;
        }
        return false;
    }
    const QUrl url = drive ? hit.data(ComputerModel::UrlRole).toUrl()
                           : collection ? hit.data(Qt::UserRole).toUrl() : QUrl();
    if (!files && !url.isValid())
        return false;
    if (middle) {
        const bool activate = mouse->modifiers().testFlag(Qt::ShiftModifier);
        if (drive)
            openInNewTab(url, activate);
        else {
            const KFileItem item(url);
            // A middle-clicked file opens in its default program, as in
            // Explorer; folders and archives open in a new tab instead.
            if (item.isDir() || Archives::urlFor(item).isValid())
                openInNewTabs({item}, activate);
            else
                FileOps::openItem(item, this);
        }
        return true;
    }
    if (separate) {
        const KFileItem item = files ? m_fileView->itemAtViewIndex(hit) : KFileItem(url);
        if (!drive && !item.isDir() && !Archives::urlFor(item).isValid())
            return false;
        skipRelease();
        if (drive)
            openNewWindow(url);
        else
            openInNewWindow({item});
        return true;
    }

    skipRelease();
    auto *selection = view->selectionModel();
    if (!selection->isSelected(hit)) {
        QItemSelectionModel::SelectionFlags flags = QItemSelectionModel::ClearAndSelect;
        if (view->selectionBehavior() == QAbstractItemView::SelectRows)
            flags |= QItemSelectionModel::Rows;
        selection->setCurrentIndex(hit, flags);
    }
    if (twice)
        FileOps::showProperties(drive ? QList<KFileItem>{KFileItem(url)} : selectedItems(), this);
    return true;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // Alt on its own enters the classic menu. Mouse gestures and shortcuts
    // using Alt must not open it on release.
    if (m_altPressedAlone && (event->type() == QEvent::MouseButtonPress
        || event->type() == QEvent::Shortcut || event->type() == QEvent::WindowDeactivate))
        m_altPressedAlone = false;
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease
        || event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        auto *focus = qApp->focusWidget();
        if (key->key() != Qt::Key_Alt)
            m_altPressedAlone = false;
        if (focus && watched == focus && focus->window() == this && !QApplication::activePopupWidget()) {
            if (key->key() == Qt::Key_Alt && !key->isAutoRepeat()) {
                if (event->type() == QEvent::KeyPress)
                    m_altPressedAlone = menuBar()->isHidden()
                        && !(key->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier));
                if (event->type() == QEvent::KeyRelease && m_altPressedAlone) {
                    m_altPressedAlone = false;
                    activateClassicMenu();
                    return true;
                }
            }
            if (event->type() == QEvent::KeyPress && handleListKey(focus, key))
                return true;
            if (event->type() == QEvent::KeyPress && handleNavKey(focus, key))
                return true;
            if (event->type() == QEvent::KeyPress && handleZoomKey(focus, key))
                return true;
            // In a text field the undo chords undo the text, not the last
            // file operation: Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z alike, on
            // the override so no window shortcut fires underneath.
            if (auto *editor = qobject_cast<QLineEdit *>(focus)) {
                const auto mods = key->modifiers() & ~Qt::KeypadModifier;
                const bool undoChord = key->key() == Qt::Key_Z
                    && mods == Qt::ControlModifier;
                const bool redoChord = (key->key() == Qt::Key_Y
                                        && mods == Qt::ControlModifier)
                    || (key->key() == Qt::Key_Z
                        && mods == (Qt::ControlModifier | Qt::ShiftModifier));
                if (undoChord || redoChord) {
                    if (event->type() == QEvent::ShortcutOverride)
                        event->accept();
                    if (event->type() == QEvent::KeyPress) {
                        if (undoChord)
                            editor->undo();
                        else
                            editor->redo();
                    }
                    return true;
                }
            }
        }
    }
    if (m_temporaryMenuBar && watched == menuBar() && event->type() == QEvent::FocusOut) {
        QTimer::singleShot(0, this, [this] {
            if (m_temporaryMenuBar && !menuBar()->hasFocus() && !QApplication::activePopupWidget()) {
                m_temporaryMenuBar = false;
                if (!Settings::alwaysShowMenus())
                    menuBar()->hide();
            }
        });
    }
    if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick
         || event->type() == QEvent::MouseButtonRelease)
        && handleItemMouse(watched, static_cast<QMouseEvent *>(event)))
        return true;

    // A local ancestor in the address bar is a drop target just like its
    // folder in the navigation pane. KIO chooses the action and handles undo.
    if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove
        || event->type() == QEvent::Drop) {
        const auto target = m_crumbLinks.value(watched);
        if (target.isLocalFile()) {
            auto *drop = static_cast<QDropEvent *>(event);
            if (!drop->mimeData()->hasUrls()) {
                drop->ignore();
                return true;
            }
            if (event->type() == QEvent::Drop)
                handleDrop(drop, target);
            drop->acceptProposedAction();
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonPress && m_crumbLinks.contains(watched)) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::MiddleButton) {
            openInNewTab(m_crumbLinks.value(watched),
                         mouse->modifiers().testFlag(Qt::ShiftModifier));
            return true;
        }
    }

    // Esc during a tab drag is the cancel the drag itself cannot tell
    // apart from a drop on the desktop: remember it here, where every
    // key press passes, and tearOffTab puts the tab back for it
    if (m_tabDragActive && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
        m_tabDragEscaped = true;
    if (m_tabDragActive && event->type() == QEvent::KeyRelease
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
        m_tabDragEscaped = true;

    if (watched == m_navBar && event->type() == QEvent::Resize)
        QTimer::singleShot(0, this, &MainWindow::layoutNavigationJoin);

    // The pointer seen over a window a drag just let go of says where the drag
    // put it, and so how much frame the compositor counted in
    if (m_measureDrop && event->type() == QEvent::Enter) {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget && widget->window() == this) {
            m_measureDrop = false;
            const QPoint pointer = static_cast<QEnterEvent *>(event)->scenePosition().toPoint();
            const QPoint frame = m_dropHotSpot - pointer;
            // Kept once two drops agree, a window held back at the screen's
            // edge measuring wrong once
            static QPoint candidate(-1, -1);
            const bool plausible = frame.x() >= 0 && frame.x() <= kMaxFrameSide
                && frame.y() >= 0 && frame.y() <= kMaxFrameTop;
            if (!plausible || frame == Settings::tabDragFrameOffset()) {
                candidate = QPoint(-1, -1);
            } else if (frame == candidate) {
                Settings::setTabDragFrameOffset(frame);
                candidate = QPoint(-1, -1);
            } else {
                candidate = frame;
            }
        }
    }

    // Middle-drag on a grip moves the window: the navigation and command
    // bars' own empty ground is glass a title bar would be held by, and a
    // middle press there answers with autoscroll or nothing, never with
    // the move the grip is for. Buttons and fields keep their own middle
    // click (paste in a field), so only the bar itself qualifies
    if (event->type() == QEvent::MouseButtonPress && isActiveWindow()
        && (watched == m_navBar || watched == m_commandBar)) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::MiddleButton) {
            auto *bar = qobject_cast<QWidget *>(watched);
            const QPoint global = mouse->globalPosition().toPoint();
            bool overControl = false;
            if (bar) {
                for (QWidget *child : bar->findChildren<QWidget *>()) {
                    if (!child->isVisible()
                        || !child->rect().contains(child->mapFromGlobal(global)))
                        continue;
                    if (qobject_cast<QAbstractButton *>(child)
                        || qobject_cast<QLineEdit *>(child)) {
                        overControl = true;
                        break;
                    }
                }
            }
            if (!overControl) {
                if (QWindow *handle = windowHandle())
                    handle->startSystemMove();
                return true;
            }
        }
    }

    // Every window installs this filter on the application, so without the
    // check on which is active the first one opened answers for all of them
    if (event->type() == QEvent::MouseButtonPress && isActiveWindow()) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        // The back and forward buttons on the side of a mouse
        if (mouse->button() == Qt::XButton1) {
            goBack();
            return true;
        }
        if (mouse->button() == Qt::XButton2) {
            goForward();
            return true;
        }
    }

    // Here rather than in the views, both answering it and neither owning what
    // changing mode means
    if (event->type() == QEvent::Wheel && isActiveWindow()) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(watched);

        QWidget *zoomable = m_fileView;
        if (isComputerView())
            zoomable = m_computerView;

        const bool ctrlHeld = wheel->modifiers().testFlag(Qt::ControlModifier);
        const bool overView = widget && zoomable
            && (widget == zoomable || zoomable->isAncestorOf(widget));
        if (ctrlHeld && overView) {
            zoomViewMode(wheel->angleDelta().y());
            return true;
        }
    }

    // Crumb links consume their own clicks below, so only the empty space, the
    // leading icon and the current segment reach here
    if (watched == m_pathBox && event->type() == QEvent::MouseButtonPress) {
        beginPathEdit();
        return true;
    }

    if (event->type() == QEvent::Resize && m_pathLayout && watched == m_pathLayout->parentWidget())
        fitCrumbTrail();
    // Not in the box's layout, so it has to be resized with it by hand
    if (watched == m_pathBox && event->type() == QEvent::Resize)
        layoutPathProgress();

    if (watched == m_searchBox && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        clearSearch();
        return true;
    }
    if (m_pathEdit && watched == m_pathEdit) {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
                && key->modifiers().testFlag(Qt::ControlModifier)) {
                submitAddress(true);
                return true;
            }
            if (key->key() == Qt::Key_Escape) {
                endPathEdit();
                return true;
            }
        }
        // Clicking away cancels, since committing on focus loss would navigate
        // somewhere the user never pressed Enter on, and the completion popup
        // counts as a focus change too, hence checking the reason
        if (event->type() == QEvent::FocusOut) {
            auto *focus = static_cast<QFocusEvent *>(event);
            if (focus->reason() != Qt::PopupFocusReason) {
                endPathEdit();
                return true;
            }
        }
    }

    // Plain labels for the same reason the crumbs are, Win7's blue task link
    // look not being something a real button can be talked into
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::isComputerView() const
{
    return m_stack && m_stack->currentWidget() == m_computerView;
}

bool MainWindow::isCollectionView() const
{
    return m_collection && m_stack->currentWidget() == m_collection;
}

void MainWindow::ensureCollectionView()
{
    if (m_collection)
        return;
    m_collection = new CollectionView;
    m_stack->addWidget(m_collection);
    m_collection->addActions({m_actSelectAll, m_actCopy, m_actCopyPath, m_actProperties});
    if (m_actRedo)
        m_collection->addAction(m_actRedo);
    connect(m_collection, &CollectionView::activated, this, [this](const QUrl &url) {
        openItems({KFileItem(url)});
    });
    connect(m_collection, &CollectionView::selectionChanged, this, [this] {
        if (!isCollectionView())
            return;
        invalidateSelection();
        updateDetailsPane();
        updateActionStates();
        if (m_previewPane->isVisible())
            m_previewPane->setItems(selectedItems());
    });
    connect(m_collection, &CollectionView::menuRequested, this, [this](const QPoint &pos) {
        QMenu menu(this);
        const auto items = selectedItems();
        if (items.isEmpty())
            menu.addAction(m_actRefresh);
        else
            buildItemContextMenu(menu, items);
        menu.exec(pos);
    });
    connect(m_collection, &CollectionView::foldersChanged, this, [] {
        refreshCollections(Locations::gallery());
    });
    connect(m_places, &NavigationPane::quickAccessChanged, this, [this] {
        if (currentUrl() == Locations::home() && isCollectionView())
            reloadCollection();
    }, Qt::QueuedConnection);
}

void MainWindow::reloadCollection()
{
    const auto position = currentPosition();
    invalidateSelection();
    m_collection->showLocation(currentUrl(), m_places->quickAccessFolders());
    m_collection->restorePosition(position);
    updateDetailsPane();
    updateActionStates();
}

void MainWindow::refreshCollections(const QUrl &location)
{
    for (MainWindow *window : std::as_const(g_windows)) {
        if (window->isCollectionView() && window->currentUrl() == location)
            window->reloadCollection();
    }
}

void MainWindow::noteFile(const QUrl &url)
{
    if (!url.isLocalFile() || !Settings::rememberFiles())
        return;
    Settings::rememberFile(url);
    // A click in Home can reorder Recent files. Wait until the view has
    // finished handling the event before replacing its rows.
    QTimer::singleShot(0, qApp, [] { refreshCollections(Locations::home()); });
}

bool MainWindow::isControlPanelView() const
{
    return m_stack && m_stack->currentWidget() == m_controlPanelView;
}

bool MainWindow::isTrashView() const
{
    return currentUrl().scheme() == QLatin1String("trash");
}

QUrl MainWindow::operationFolder() const
{
    const QUrl current = currentUrl();
    if (Locations::isCollection(current))
        return {};
    // Nothing can be created in a search result, so those commands act on the
    // folder that was searched
    if (Locations::isSearch(current))
        return Locations::searchFolder(current);
    return current;
}

void MainWindow::showLocation(const QUrl &url)
{
    invalidateSelection();
    m_pendingScroll = -1;
    m_pendingSelection.clear();
    m_pendingRename = false;

    // Back, Forward and the rest show a location without a redirect, which
    // takes the last one's notice away with it
    m_modeRedirected = m_pendingModeRedirect;
    m_pendingModeRedirect = false;

    if (isCollectionView() && !Locations::isCollection(url)) {
        const QSignalBlocker blocker(m_collection);
        m_collection->leave();
        if (m_previewPane->isVisible())
            m_previewPane->setItems({});
    }
    if (Locations::isCollection(url)) {
        m_loading = false;
        m_loadingTimer->stop();
        stopPathProgress();
        ensureCollectionView();
        m_stack->setCurrentWidget(m_collection);
        m_collection->showLocation(url, m_places->quickAccessFolders());
        if (m_previewPane->isVisible())
            m_previewPane->setItems({});
    } else if (Locations::isComputer(url)) {
        // Never handed to KIO, there being no worker, and this page is built
        // in process and always ready so a pending placeholder is cancelled
        m_loading = false;
        m_loadingTimer->stop();
        stopPathProgress();
        m_stack->setCurrentWidget(m_computerView);

        // Win7 opens this page in tiles, so it falls back to its own mode
        // rather than the global default
        Settings::ViewMode mode = Settings::ViewMode::Tiles;
        if (Settings::hasViewModeFor(url))
            mode = Settings::viewModeFor(url);
        m_computerView->setViewMode(mode);
    } else if (Locations::isControlPanel(url)) {
        // Built in process like the drives page, so nothing is loading either
        m_loading = false;
        m_loadingTimer->stop();
        stopPathProgress();
        m_stack->setCurrentWidget(m_controlPanelView);
        m_controlPanelView->showPath(Locations::controlPanelPage(url));
    } else {
        m_stack->setCurrentWidget(m_listPage);
        m_model->setUrl(url);

        // Not through the path a user takes, which would write this folder's
        // mode back out as the default for every folder
        m_fileView->setViewMode(Settings::viewModeFor(url));
    }

    setControlPanelLayout(Locations::isControlPanel(url));
    m_places->setCurrentUrl(url);
    setCrumbTrail(url);

    m_fileView->setDestination(operationFolder());

    // A stale filter would narrow the new folder with no visible cause, and
    // search results keep their term, that being what produced them
    const bool search = Locations::isSearch(url);
    {
        QSignalBlocker blocker(m_searchBox);
        const QString text = search ? Locations::searchTerm(url) : QString();
        if (m_searchBox->text() != text)
            m_searchBox->setText(text);
        updateSearchFont();
    }
    if (search) {
        applySearchFilters(SearchQueryParser::parse(m_searchBox->text()), url, false);
    } else {
        m_model->setFilter({});
    }
    // Neither has a folder to search
    m_searchBox->setEnabled(!Locations::isComputer(url)
                            && !Locations::isControlPanel(url));
    restorePosition();

    updateWindowTitle();
    updateTabLabel(m_currentTab);
    updateDetailsPane();
    updateListMessage();
    updateNotification();
    updateSearchAgainBar();
    updateActionStates();

    m_dwellTimer->stop();
    if (url.isLocalFile()) {
        m_dwellUrl = url;
        m_dwellTimer->start();
    }
    SessionStore::instance()->windowsChanged();
}

void MainWindow::navigateTo(const QUrl &url)
{
    if (!url.isValid())
        return;

    // The mode can send the window somewhere other than where it was asked
    // to go, and only the allowed location goes into the history
    const QUrl target = locationForMode(url);
    const bool redirected = !target.matches(url, QUrl::StripTrailingSlash);

    if (target.matches(currentUrl(), QUrl::StripTrailingSlash)) {
        // Already there, but a request turned away still says why
        if (redirected)
            showModeNotice();
        return;   // no sound and no history entry for navigating nowhere
    }

    navSound()->play();
    m_pendingModeRedirect = redirected;
    pushHistory(target);
    showLocation(target);
}

void MainWindow::showModeNotice()
{
    m_modeRedirected = true;
    updateNotification();
}

void MainWindow::goBack()
{
    visitHistory(m_historyIndex - 1);
}

void MainWindow::goForward()
{
    visitHistory(m_historyIndex + 1);
}

void MainWindow::visitHistory(int index)
{
    if (index < 0 || index >= m_history.size() || index == m_historyIndex)
        return;
    savePosition();
    navSound()->play();
    m_historyIndex = index;
    showLocation(m_history.at(m_historyIndex));
    updateNavButtons();
}

ViewPosition MainWindow::currentPosition() const
{
    ViewPosition position;
    if (isCollectionView()) {
        position = m_collection->position();
    } else if (!isComputerView() && !isControlPanelView()) {
        position.selection = m_loading && !m_pendingSelection.isEmpty()
            ? m_pendingSelection : selectedUrls();
        position.scroll = m_pendingScroll >= 0 ? m_pendingScroll : m_fileView->scrollPosition();
        position.sortColumn = m_model->sortColumn();
        position.sortOrder = int(m_model->sortOrder());
        position.groupColumn = m_fileView->groupColumn();
        position.headerState = m_fileView->headerState();
    }
    position.filter = m_searchBox->text();
    return position;
}

void MainWindow::savePosition()
{
    if (m_historyIndex < 0 || isControlPanelView() || isComputerView())
        return;
    // Keep a bounded working set even when browsing through many large folders.
    m_positions.insert(m_historyIndex, currentPosition());
    if (m_positions.size() > kMaxRecentEntries) {
        const int first = m_positions.firstKey(), last = m_positions.lastKey();
        m_positions.remove(m_historyIndex - first > last - m_historyIndex ? first : last);
    }
}

void MainWindow::restorePosition()
{
    if (!m_positions.contains(m_historyIndex))
        return;
    const ViewPosition position = m_positions.take(m_historyIndex);
    if (isCollectionView()) {
        const QSignalBlocker blocker(m_searchBox);
        m_searchBox->setText(position.filter);
        updateSearchFont();
        m_collection->restorePosition(position);
        return;
    }
    if (isComputerView() || isControlPanelView())
        return;
    // The folder's own view first, so the selection lands under the sort
    // and grouping it was taken with
    if (!position.headerState.isEmpty())
        m_fileView->setHeaderState(position.headerState);
    if (position.groupColumn != -2)
        m_fileView->setGroupColumn(position.groupColumn);
    if (position.sortColumn >= 0 && position.sortOrder >= 0)
        m_fileView->sortBy(position.sortColumn,
                           position.sortOrder == int(Qt::DescendingOrder)
                               ? Qt::DescendingOrder : Qt::AscendingOrder);
    m_searchBox->setText(position.filter);
    if (!position.selection.isEmpty())
        selectOnArrival(position.selection);
    if (m_loading)
        m_pendingScroll = position.scroll;
    else if (position.scroll >= 0)
        m_fileView->setScrollPosition(position.scroll);
}

void MainWindow::goUp()
{
    const QUrl current = currentUrl();
    if (Locations::isComputer(current) || Locations::isCollection(current))
        return;   // Computer is the top of the tree, with nowhere above it

    // The page above, the way the crumbs read, and the home page has nothing
    // above it as Computer has nothing
    if (Locations::isControlPanel(current)) {
        const QString page = Locations::controlPanelPage(current);
        if (page.isEmpty())
            return;

        QString parent;
        const int slash = page.lastIndexOf(QLatin1Char('/'));
        if (slash >= 0)
            parent = page.left(slash);
        navigateTo(Locations::controlPanel(ControlPanel::View::resolvePath(parent)));
        return;
    }

    // The folder that was searched is the only sensible parent for results
    if (Locations::isSearch(current)) {
        navigateTo(Locations::searchFolder(current));
        return;
    }

    // Up out of an archive's root lands in the folder the archive sits in, the
    // ordinary walk carrying on and producing a location nothing can list
    if (Archives::isInsideArchive(current)) {
        const QUrl archiveFile = Archives::archiveFileFor(current);
        if (archiveFile.isValid()
            && QDir::cleanPath(current.path())
                   == QDir::cleanPath(archiveFile.path())) {
            navigateTo(KIO::upUrl(archiveFile));
            selectOnArrival({archiveFile});
            return;
        }
    }

    // The ordinary walk stops at the filesystem root, where Win7 goes on to
    // Computer instead
    if (current.isLocalFile()
        && QDir::cleanPath(current.toLocalFile()) == QLatin1String("/")) {
        navigateTo(Locations::computer());
        return;
    }

    const QUrl parent = KIO::upUrl(current);
    if (parent.isValid() && !parent.matches(current, QUrl::StripTrailingSlash)) {
        navigateTo(parent);
        if (current.isLocalFile() && currentUrl().matches(parent, QUrl::StripTrailingSlash))
            selectOnArrival({current.adjusted(QUrl::StripTrailingSlash)});
    }
}

void MainWindow::refresh()
{
    // Drawn again from what the system reports now, there being no listing to
    // read again
    if (isControlPanelView()) {
        m_controlPanelView->showPath(m_controlPanelView->currentPath());
        return;
    }

    if (isCollectionView()) {
        m_places->refresh();
        reloadCollection();
        return;
    }
    if (isComputerView())
        m_computerModel->refresh();
    else
        m_model->refresh();
    m_places->refresh();
}

void MainWindow::pushHistory(const QUrl &url)
{
    // Navigating to the current location again must not grow the history
    if (m_historyIndex >= 0 && m_history.at(m_historyIndex) == url)
        return;
    savePosition();
    // Drop any forward entries before branching to a new location
    while (m_history.size() > m_historyIndex + 1) {
        m_positions.remove(m_history.size() - 1);
        m_history.removeLast();
    }
    m_history.append(url);
    m_historyIndex = m_history.size() - 1;
    updateNavButtons();
}

void MainWindow::updateNavButtons()
{
    if (m_backBtn)
        m_backBtn->setEnabled(m_historyIndex > 0);
    if (m_forwardBtn)
        m_forwardBtn->setEnabled(m_historyIndex < m_history.size() - 1);
}

void MainWindow::updateWindowTitle()
{
    // The last crumb, so the title agrees with the address bar, or the
    // whole path where Folder Options asks for it
    const QList<Crumb> crumbs = crumbsFor(currentUrl());
    QString label = tr("Computer");
    if (!crumbs.isEmpty())
        label = crumbs.last().label;
    const QUrl here = currentUrl();
    if (Settings::fullPathInTitle() && here.isLocalFile())
        label = displayPath(here);
    else if (Settings::fullPathInTitle() && here.scheme() == QLatin1String("admin"))
        label = displayPath(here);
    setWindowTitle(label);

    // Win7's search box names the folder it will search, and on every Control
    // Panel page the Control Panel as a whole
    if (Locations::isControlPanel(currentUrl()))
        m_searchBox->setPlaceholderText(tr("Search Control Panel"));
    else
        m_searchBox->setPlaceholderText(tr("Search %1").arg(label));
}

void MainWindow::updateSearchFont()
{
    QFont font = m_searchBox->font();
    const bool placeholder = m_searchBox->text().isEmpty();
    m_searchIcon->setVisible(placeholder);
    m_clearSearch->setVisible(!placeholder);
    if (font.italic() != placeholder) {
        font.setItalic(placeholder);
        m_searchBox->setFont(font);
    }
}

void MainWindow::clearSearch()
{
    if (Locations::isSearch(currentUrl())) {
        const QUrl folder = Locations::searchFolder(currentUrl());
        if (m_historyIndex > 0 && m_history.at(m_historyIndex - 1).matches(
                folder, QUrl::StripTrailingSlash))
            goBack();
        else
            navigateTo(folder);
    }
    m_searchBox->clear();
    if (isCollectionView())
        m_collection->setFocus(Qt::ShortcutFocusReason);
    else if (!isComputerView() && !isControlPanelView())
        m_fileView->focusView();
}

void MainWindow::applySearchFilters(const SearchQuery &query, const QUrl &location,
                                    bool matchName)
{
    const QString name = matchName ? query.term : QString();
    const QUrl folder = Locations::isBalooSearch(location)
        ? Locations::searchFolder(location) : QUrl();
    const QString folderPath = folder.isLocalFile()
        ? QDir::cleanPath(folder.toLocalFile()) : QString();
    const QString prefix = folderPath.isEmpty() || folderPath == QLatin1String("/")
        ? QString() : folderPath + QLatin1Char('/');
    if (!query.hasFilters() && prefix.isEmpty()) {
        m_model->setFilter(name);
        return;
    }

    const QDate today = query.modifiedDays >= 0 ? QDate::currentDate() : QDate();
    m_model->setFilter(name, [query, folderPath, prefix, today](const KFileItem &item) {
        if (!prefix.isEmpty()) {
            const QString path = QDir::cleanPath(item.url().toLocalFile());
            if (path != folderPath && !path.startsWith(prefix))
                return false;
        }
        return query.matches(item, today);
    });
}

void MainWindow::navigateToSearch(const QString &originalText, const QUrl &folder,
                                  bool contents, bool indexed)
{
    const SearchQuery query = SearchQueryParser::parse(originalText);
    if (query.isEmpty() || !folder.isValid())
        return;

    Settings::addRecentSearch(originalText);
    if (m_searchHistory)
        m_searchHistory->setStringList(Settings::recentSearches());

    const bool balooKnown =
        KProtocolInfo::isKnownProtocol(QStringLiteral("baloosearch"));
    const bool walkKnown =
        KProtocolInfo::isKnownProtocol(QStringLiteral("filenamesearch"));
    if (!balooKnown && !walkKnown) {
        m_details->showMessage(tr("Searching subfolders needs kio-extras. "
                                  "Showing matches in this folder only."));
        return;
    }

    // An installed Baloo worker may have a disabled, stale or partial index.
    // Scan the requested folder unless the user explicitly chose the index,
    // and only then when the indexer is actually running. The worker being
    // merely activatable says nothing: with the indexer off it answers
    // every query with an empty listing, which looks like "no matches".
    bool useBaloo = balooKnown && indexed && !query.term.isEmpty();
    if (useBaloo
        && QDBusConnection::sessionBus().interface()->serviceOwner(
               QStringLiteral("org.kde.baloo")).value().isEmpty()) {
        useBaloo = false;
        m_details->showMessage(tr("Baloo index is off, so scanning this folder directly. "
                                   "Enable Baloo in System Settings for indexed content search."));
    }
    if (!useBaloo && !walkKnown) {
        m_details->showMessage(tr("Install kio-extras to scan this folder, or select Index only for potentially incomplete results."));
        return;
    }
    const QUrl target = useBaloo
        ? Locations::balooSearch(folder, query.term, originalText)
        : Locations::search(folder,
                            query.term.isEmpty() ? QStringLiteral(".") : query.term,
                            contents, originalText);
    if (target.matches(currentUrl(), QUrl::StripTrailingSlash)) {
        applySearchFilters(query, target, false);
        updateDetailsPane();
        updateListMessage();
        return;
    }
    navigateTo(target);
}

void MainWindow::startSearch()
{
    const QString term = m_searchBox->text().trimmed();
    const QUrl folder = operationFolder();
    if (term.isEmpty() || isComputerView() || !folder.isValid())
        return;

    // With subfolder search off, Enter does nothing beyond what typing did
    if (!Settings::searchSubfolders())
        return;

    navigateToSearch(term, folder, Settings::searchFileContents());
}

// Voice typing for the search box. Qt has no speech recognition of its own.
// Dikte (yusufipk/dikte) is preferred when installed: it owns the
// microphone, the model and the cleanup, and answers a toggle with the
// transcript as JSON on stdout. Without it, a short clip is recorded here
// and handed to whisper.cpp's command line tool; with neither installed
// this says what to install instead of pretending to listen.
void MainWindow::dictateSearch()
{
    QString dikte = QStandardPaths::findExecutable(QStringLiteral("dikte"));
    if (dikte.isEmpty()) {
        // Dikte installs into ~/.local/bin, which a desktop session's PATH
        // does not always contain
        const QString localBin = QDir::homePath() + QStringLiteral("/.local/bin/dikte");
        if (QFileInfo(localBin).isExecutable())
            dikte = localBin;
    }
    if (!dikte.isEmpty()) {
        if (m_dictating) {
            auto *process = new QProcess(this);
            connect(process, &QProcess::finished, this,
                    [this, process](int exitCode, QProcess::ExitStatus status) {
                m_dictating = false;
                m_dictate->setEnabled(true);
                QString transcribed;
                const QByteArray output = process->readAllStandardOutput();
                const QJsonDocument doc = QJsonDocument::fromJson(output);
                if (doc.isObject())
                    transcribed = doc.object().value(QStringLiteral("text")).toString().trimmed();
                if (transcribed.isEmpty())
                    transcribed = QString::fromUtf8(output).trimmed();
                process->deleteLater();
                if (status == QProcess::NormalExit && exitCode == 0 && !transcribed.isEmpty()) {
                    const QString current = m_searchBox->text();
                    m_searchBox->setText(current.isEmpty() ? transcribed : current + QLatin1Char(' ') + transcribed);
                    m_searchBox->setCursorPosition(m_searchBox->text().size());
                } else {
                    m_details->showMessage(tr("Nothing was understood."));
                }
            });
            process->start(dikte, {QStringLiteral("toggle"), QStringLiteral("--wait"), QStringLiteral("--json")});
            QTimer::singleShot(180000, process, &QProcess::kill);
            return;
        }
        m_dictating = true;   // the button stays live: clicking it again stops
        m_searchBox->setFocus();
        m_details->showMessage(tr("Listening… click the microphone again when done."));
        QProcess::startDetached(dikte, {QStringLiteral("toggle")});
        QTimer::singleShot(120000, this, [this] {
            if (m_dictating) {
                m_dictating = false;
                m_dictate->setEnabled(true);
            }
        });
        return;
    }

    const QString whisper = QStandardPaths::findExecutable(QStringLiteral("whisper-cli"));
    QString model = qEnvironmentVariable("WIN7NUX_WHISPER_MODEL");
    if (model.isEmpty()) {
        const QString dir = QDir::homePath() + QStringLiteral("/.local/share/win7nux/whisper");
        for (const QString &name : {QStringLiteral("ggml-large-v3.bin"), QStringLiteral("ggml-medium.bin"),
                                    QStringLiteral("ggml-small.bin"), QStringLiteral("ggml-base.bin"),
                                    QStringLiteral("ggml-tiny.bin")}) {
            const QString candidate = dir + QLatin1Char('/') + name;
            if (QFileInfo(candidate).isFile()) {
                model = candidate;
                break;
            }
        }
    }
    if (whisper.isEmpty() || model.isEmpty() || !QFileInfo(model).isFile()) {
        MessageBoxes::showInformation(this, tr("Voice typing"),
            tr("Voice typing needs Dikte or whisper.cpp with a speech model."),
            tr("Install Dikte from github.com/yusufipk/dikte, or whisper.cpp with a ggml model in "
               "~/.local/share/win7nux/whisper/ (or set WIN7NUX_WHISPER_MODEL)."));
        return;
    }
    const QAudioDevice input = QMediaDevices::defaultAudioInput();
    if (input.isNull()) {
        MessageBoxes::showError(this, tr("Voice typing"), tr("No microphone input was found."));
        return;
    }

    auto *dir = new QTemporaryDir;
    const QString wavPath = dir->filePath(QStringLiteral("voice.wav"));
    auto *session = new QMediaCaptureSession(this);
    auto *recorder = new QMediaRecorder(this);
    auto *audioInput = new QAudioInput(input, this);
    session->setAudioInput(audioInput);
    session->setRecorder(recorder);
    recorder->setOutputLocation(QUrl::fromLocalFile(wavPath));
    recorder->setAudioChannelCount(1);
    recorder->setAudioSampleRate(16000);
    m_dictate->setEnabled(false);
    m_details->showMessage(tr("Listening…"));
    connect(recorder, &QMediaRecorder::errorChanged, this, [this, session, recorder, dir] {
        if (recorder->error() == QMediaRecorder::NoError)
            return;
        m_dictate->setEnabled(true);
        m_details->showMessage(tr("Recording failed: %1").arg(recorder->errorString()));
        session->deleteLater();
        recorder->deleteLater();
        delete dir;
    });
    connect(recorder, &QMediaRecorder::recorderStateChanged, this,
            [this, session, recorder, audioInput, dir, wavPath, whisper, model](QMediaRecorder::RecorderState state) {
        if (state != QMediaRecorder::StoppedState)
            return;
        session->deleteLater();
        recorder->deleteLater();
        audioInput->deleteLater();
        auto *process = new QProcess(this);
        connect(process, &QProcess::finished, this,
                [this, process, dir, wavPath](int exitCode, QProcess::ExitStatus status) {
            m_dictate->setEnabled(true);
            QFile transcribedFile(wavPath + QStringLiteral(".txt"));
            const QString transcribed = transcribedFile.open(QIODevice::ReadOnly)
                ? QString::fromUtf8(transcribedFile.readAll()).trimmed() : QString();
            process->deleteLater();
            delete dir;
            if (status == QProcess::NormalExit && exitCode == 0 && !transcribed.isEmpty()) {
                const QString current = m_searchBox->text();
                m_searchBox->setText(current.isEmpty() ? transcribed : current + QLatin1Char(' ') + transcribed);
                m_searchBox->setFocus();
                m_searchBox->setCursorPosition(m_searchBox->text().size());
            } else {
                m_details->showMessage(tr("Nothing was understood."));
            }
        });
        process->start(whisper, {QStringLiteral("-m"), model, QStringLiteral("-f"), wavPath,
                                  QStringLiteral("-l"), QStringLiteral("tr"), QStringLiteral("-nt"),
                                  QStringLiteral("-of"), wavPath});
    });
    recorder->record();
    QTimer::singleShot(15000, recorder, &QMediaRecorder::stop);
}

void MainWindow::openNewWindow(const QUrl &url)
{
    QUrl target = url;
    if (!target.isValid())
        target = startLocation();

    // The delete on close flag set in the constructor owns this
    auto *window = new MainWindow(target);
    window->show();
}

QUrl MainWindow::startLocation()
{
    if (Settings::appMode() == Settings::AppMode::ControlPanelOnly)
        return Locations::controlPanel();
    return Settings::openOnHome() ? Locations::home() : Locations::computer();
}

QUrl MainWindow::tabUrl(int index) const
{
    if (index == m_currentTab)
        return currentUrl();
    if (index < 0 || index >= m_tabs.size())
        return {};
    const TabState &state = m_tabs.at(index);
    if (state.historyIndex < 0 || state.historyIndex >= state.history.size())
        return {};
    return state.history.at(state.historyIndex);
}

int MainWindow::tabShowing(const QUrl &url) const
{
    if (currentUrl().matches(url, QUrl::StripTrailingSlash))
        return m_currentTab;
    for (int i = 0; i < m_tabs.size(); ++i) {
        if (i != m_currentTab && tabUrl(i).matches(url, QUrl::StripTrailingSlash))
            return i;
    }
    return -1;
}

MainWindow::TabState MainWindow::currentTabState() const
{
    TabState state;
    state.history = m_history;
    state.historyIndex = m_historyIndex;
    state.positions = m_positions;
    if (!isControlPanelView())
        state.mode = currentViewMode();
    if (!isComputerView() && !isControlPanelView())
        state.positions.insert(m_historyIndex, currentPosition());
    return state;
}

void MainWindow::saveCurrentTab()
{
    if (m_currentTab >= 0 && m_currentTab < m_tabs.size())
        m_tabs[m_currentTab] = currentTabState();
}

void MainWindow::restoreTab(const TabState &state)
{
    m_history = state.history;
    m_historyIndex = state.historyIndex;
    if (m_history.isEmpty()) {
        m_history = {startLocation()};
        m_historyIndex = 0;
    }
    m_historyIndex = qBound(0, m_historyIndex, int(m_history.size()) - 1);
    updateNavButtons();

    m_positions = state.positions;
    const auto mode = state.mode;
    showLocation(currentUrl());
    if (mode && !isControlPanelView()) {
        if (isComputerView())
            m_computerView->setViewMode(*mode);
        else
            m_fileView->setViewMode(*mode);
    }
}

void MainWindow::switchToTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    if (index == m_currentTab) {
        m_tabStrip->setCurrentIndex(index);
        return;
    }
    if (m_pathEdit)
        endPathEdit();
    saveCurrentTab();
    m_currentTab = index;
    m_tabStrip->setCurrentIndex(index);
    restoreTab(m_tabs.at(index));
}

int MainWindow::insertTab(int at, const TabState &state, bool activate)
{
    at = qBound(0, at, int(m_tabs.size()));
    m_tabs.insert(at, state);
    if (at <= m_currentTab)
        ++m_currentTab;

    const QUrl url = state.history.value(state.historyIndex);
    const QList<Crumb> crumbs = crumbsFor(url);
    const QString label = crumbs.isEmpty() ? tr("Computer") : crumbs.last().label;
    m_tabStrip->insertTab(at, locationIcon(url), label,
                          url.isLocalFile() ? displayPath(url) : label);
    m_tabStrip->setCurrentIndex(m_currentTab);
    updateTabStripVisibility();
    m_actReopenTab->setEnabled(!m_closedTabs.isEmpty());
    SessionStore::instance()->windowsChanged();

    if (activate)
        switchToTab(at);
    return at;
}

void MainWindow::openInNewTab(const QUrl &url, bool activate)
{
    if (!url.isValid())
        return;
    TabState state;
    state.history = {locationForMode(url)};
    state.historyIndex = 0;
    insertTab(m_tabs.size(), state, activate);
}

void MainWindow::openInNewTabs(const QList<KFileItem> &items, bool activate)
{
    // Only the things this application can browse, as for a new window
    for (const KFileItem &item : items) {
        QUrl url;
        if (item.isDir())
            url = item.url();
        else
            url = Archives::urlFor(item);
        if (!url.isValid())
            continue;
        openInNewTab(url, activate);
        activate = false;
    }
}

void MainWindow::newTab()
{
    TabState state;
    state.history = {startLocation()};
    state.historyIndex = 0;
    insertTab(m_tabs.size(), state, true);
}

void MainWindow::closeTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    // The last tab takes the window with it, as in Windows 11
    if (m_tabs.size() == 1) {
        close();
        return;
    }

    if (index == m_currentTab)
        saveCurrentTab();
    m_closedTabs.append(m_tabs.at(index));
    while (m_closedTabs.size() > kMaxClosedTabs)
        m_closedTabs.removeFirst();
    m_actReopenTab->setEnabled(true);

    const bool wasCurrent = index == m_currentTab;
    m_tabs.removeAt(index);
    m_tabStrip->removeTab(index);

    if (wasCurrent) {
        // The tab to the right takes its place, or the one to the left at the end
        m_currentTab = qMin(index, int(m_tabs.size()) - 1);
        m_tabStrip->setCurrentIndex(m_currentTab);
        restoreTab(m_tabs.at(m_currentTab));
    } else {
        if (index < m_currentTab)
            --m_currentTab;
        m_tabStrip->setCurrentIndex(m_currentTab);
    }
    updateTabStripVisibility();
    SessionStore::instance()->windowsChanged();
}

void MainWindow::closeOtherTabs(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    switchToTab(index);
    for (int i = m_tabs.size() - 1; i >= 0; --i) {
        if (i != m_currentTab)
            closeTab(i);
    }
}

void MainWindow::closeTabsToLeft(int index)
{
    if (index <= 0 || index >= m_tabs.size())
        return;
    if (m_currentTab < index)
        switchToTab(index);
    for (int i = index - 1; i >= 0; --i)
        closeTab(i);
}

void MainWindow::closeTabsToRight(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    if (m_currentTab > index)
        switchToTab(index);
    for (int i = m_tabs.size() - 1; i > index; --i)
        closeTab(i);
}

void MainWindow::reopenClosedTab()
{
    reopenClosedTabAt(int(m_closedTabs.size()) - 1);
}

void MainWindow::reopenClosedTabAt(int index)
{
    if (index < 0 || index >= m_closedTabs.size())
        return;
    const TabState state = m_closedTabs.takeAt(index);
    insertTab(m_tabs.size(), state, true);
}

void MainWindow::addClosedTabsMenu(QMenu *parentMenu)
{
    QMenu *recent = parentMenu->addMenu(tr("Recently closed tabs"));
    recent->setToolTipsVisible(true);
    recent->setEnabled(m_actReopenTab->isEnabled());
    connect(m_actReopenTab, &QAction::enabledChanged, recent, &QWidget::setEnabled);
    connect(recent, &QMenu::aboutToShow, recent, [this, recent] {
        recent->clear();
        for (int i = int(m_closedTabs.size()) - 1; i >= 0; --i) {
            const TabState &state = m_closedTabs.at(i);
            const QUrl url = state.history.value(state.historyIndex);
            QString title = displayPath(url);
            if (Locations::isSearch(url)) {
                title = tr("Search for %1 in %2").arg(Locations::searchTerm(url),
                                                     displayPath(Locations::searchFolder(url)));
            } else if (Locations::isComputer(url) || Locations::isCollection(url)
                       || Locations::isControlPanel(url)) {
                const QList<Crumb> crumbs = crumbsFor(url);
                if (!crumbs.isEmpty())
                    title = crumbs.last().label;
            }
            const QString filter = state.positions.value(state.historyIndex).filter;
            if (!filter.isEmpty())
                title = tr("%1 (filter: %2)").arg(title, filter);
            QString label = recent->fontMetrics().elidedText(title.simplified(), Qt::ElideMiddle, 460);
            label.replace(QLatin1Char('&'), QStringLiteral("&&"));
            QAction *action = recent->addAction(label, this, [this, i] { reopenClosedTabAt(i); });
            action->setToolTip(QStringLiteral("<qt>%1</qt>").arg(title.toHtmlEscaped()));
        }
        recent->addSeparator();
        recent->addAction(tr("Clear closed tabs"), this, [this] {
            m_closedTabs.clear();
            m_actReopenTab->setEnabled(false);
        });
    });
}

void MainWindow::duplicateTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    const TabState state = index == m_currentTab ? currentTabState() : m_tabs.at(index);
    insertTab(index + 1, state, true);
}

MainWindow::TabState MainWindow::takeTab(int index)
{
    const TabState state = index == m_currentTab ? currentTabState() : m_tabs.at(index);

    // Taken out without going on the closed list, the tab living on elsewhere
    const bool wasCurrent = index == m_currentTab;
    m_tabs.removeAt(index);
    m_tabStrip->removeTab(index);
    if (wasCurrent) {
        m_currentTab = qMin(index, int(m_tabs.size()) - 1);
        m_tabStrip->setCurrentIndex(m_currentTab);
        restoreTab(m_tabs.at(m_currentTab));
    } else {
        if (index < m_currentTab)
            --m_currentTab;
        m_tabStrip->setCurrentIndex(m_currentTab);
    }
    updateTabStripVisibility();
    return state;
}

MainWindow *MainWindow::windowFromState(const TabState &state)
{
    auto *window = new MainWindow(state.history.value(state.historyIndex, startLocation()));
    window->m_history = state.history;
    window->m_historyIndex = qBound(0, state.historyIndex, int(state.history.size()) - 1);
    window->updateNavButtons();
    window->m_positions = state.positions;
    window->restorePosition();
    return window;
}

MainWindow *MainWindow::detachTab(int index)
{
    if (index < 0 || index >= m_tabs.size() || m_tabs.size() < 2)
        return nullptr;
    return windowFromState(takeTab(index));
}

void MainWindow::moveTabToNewWindow(int index)
{
    if (MainWindow *window = detachTab(index))
        window->show();
}

QPixmap MainWindow::tabDragPixmap(const QUrl &url, const QString &label)
{
    // The tab itself, travelling: a selected tab as the strip draws one —
    // its gradient, border, icon, name and close cross — with a soft
    // shadow under it, at something like a tab's own size
    QPixmap pixmap(208, 40);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF tabRect(3, 2, 202, 32);
    QPainterPath shadow;
    shadow.addRoundedRect(QRectF(5, 5, 202, 32), 6, 6);
    painter.fillPath(shadow, QColor(0, 0, 0, 45));

    QPainterPath path;
    path.addRoundedRect(tabRect, 6, 6);
    QLinearGradient fill(tabRect.topLeft(), tabRect.bottomLeft());
    fill.setColorAt(0.0, QColor(255, 255, 255, 250));
    fill.setColorAt(0.48, QColor(238, 247, 253, 250));
    fill.setColorAt(0.55, QColor(214, 233, 246, 250));
    fill.setColorAt(1.0, QColor(203, 225, 242, 250));
    painter.fillPath(path, fill);
    painter.setPen(QPen(QColor(70, 97, 126, 255), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);

    locationIcon(url).paint(&painter, QRect(11, 10, 16, 16));
    QFont font = painter.font();
    font.setPointSize(9);
    painter.setFont(font);
    painter.setPen(QColor(0x1E, 0x1E, 0x1E));
    const QString text = painter.fontMetrics().elidedText(label, Qt::ElideRight, 148);
    painter.drawText(QRect(33, 2, 152, 32),
                     Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, text);

    // The close cross at the tab's right end, as a real tab carries it
    painter.setPen(QPen(QColor(0x1E, 0x1E, 0x1E, 200), 1.4));
    painter.drawLine(191, 14, 199, 22);
    painter.drawLine(199, 14, 191, 22);
    painter.end();
    return pixmap;
}

void MainWindow::tearOffTab(int index, const QPoint &grab)
{
    if (index < 0 || index >= m_tabs.size())
        return;

    // Only the tab travels, as in Windows 11: the tab comes off the row
    // the moment it is dragged out of it, and what follows the pointer is
    // the tab itself — its picture, icon and name — not a window. No
    // window is made for it on the way; its state rides in the drag.
    // Dropped on another window's tab row it joins there, dropped back
    // on this row it lands where it was released, and dropped anywhere
    // else it opens there as a window of its own. The window's only tab
    // travels the same way: this window empties behind the drag (it
    // stays shown — a drag begun from a hidden window can be refused
    // outright, taking the whole gesture with it) and closes for good
    // once the tab lands elsewhere, or takes its tab back if let go
    // over it again
    const int originalIndex = index;
    // Where the strip sits in this window's client area, measured now:
    // the grabbed point's client offset in the window it lands in is
    // this plus the grab's place in the tab, and guessing the strip at
    // the client's top put the window off by its actual distance down
    // from it (the menu bar's height, when shown, included)
    const QPoint stripOrigin = m_tabStrip->mapTo(this, QPoint(0, 0));
    const bool loneTab = m_tabs.size() == 1;
    TabState state;
    if (loneTab) {
        state = currentTabState();
        m_tabs.clear();
        m_currentTab = -1;
        m_tabStrip->removeTab(0);
        updateTabStripVisibility();
    } else {
        state = takeTab(index);
    }
    const QPointer<MainWindow> self(this);

    const QUrl url = state.history.value(state.historyIndex);
    const QList<Crumb> crumbs = crumbsFor(url);
    const QString label = crumbs.isEmpty() ? windowTitle() : crumbs.last().label;

    auto *data = new QMimeData;
    QByteArray tab;
    {
        QDataStream stream(&tab, QIODevice::WriteOnly);
        stream << qint64(QCoreApplication::applicationPid()) << quintptr(this) << label
               << state.history << state.historyIndex << state.positions;
    }
    data->setData(TabStrip::tabMimeType(), tab);

    auto *drag = new QDrag(m_tabStrip);
    drag->setMimeData(data);
    const QPixmap pixmap = tabDragPixmap(url, label);
    drag->setPixmap(pixmap);
    drag->setHotSpot(QPoint(qBound(4, grab.x() + 3, pixmap.width() - 4),
                            qBound(4, grab.y(), pixmap.height() - 4)));

    m_tabDragConsumed = false;
    m_tabDragEscaped = false;
    m_tabDragActive = true;
    drag->exec(Qt::MoveAction);
    m_tabDragActive = false;
    drag->deleteLater();

    // What the drag left behind is decided a turn later, once the event
    // that ended it has finished being applied (see finishTearOff)
    QTimer::singleShot(0, this,
                       [this, self, state, originalIndex, loneTab, stripOrigin,
                        grab] {
        if (self)
            finishTearOff(state, originalIndex, loneTab, stripOrigin,
                          grab);
    });

}

void MainWindow::finishTearOff(const TabState &state, int originalIndex, bool loneTab,
                               const QPoint &stripOrigin,
                               const QPoint &grab)
{
    // Esc ends a drag without the button coming up, and the drag takes
    // the press for itself before any filter here can see it: the tab
    // still being held down is the abort's signature, where a drop has
    // already let go. Read here, a turn after the drag, once the event
    // that ended it has finished being applied — read during that
    // dispatch the state still showed the button down for every drop,
    // and every let-go tab was put back as if escaped from
    if (!m_tabDragConsumed && (QGuiApplication::mouseButtons() & Qt::LeftButton))
        m_tabDragEscaped = true;

    // Joined elsewhere: a lone tab's window has nothing left to show
    if (m_tabDragConsumed) {
        if (loneTab) {
            m_absorbed = true;
            close();
        }
        return;
    }

    // Escaped from: the tab goes back where it was taken from, and this
    // window comes back to the front with it
    if (m_tabDragEscaped) {
        if (loneTab) {
            insertTab(0, state, true);
            show();
        } else {
            insertTab(qBound(0, originalIndex, int(m_tabs.size())), state, false);
        }
        raise();
        activateWindow();
        return;
    }

    // Let go anywhere else — the desktop, another window's body, anywhere
    // but a tab row: it opens there as a window of its own, at the place
    // it was let go, and a lone tab's emptied window closes behind it
    if (MainWindow *window = windowFromState(state)) {
        const QSize size = (isMaximized() || isFullScreen()) && normalGeometry().isValid()
            ? normalGeometry().size()
            : this->size();
        window->setWindowState(window->windowState()
                               & ~(Qt::WindowMaximized | Qt::WindowFullScreen));
        window->resize(size);
        // Shown through a short fade, so a dropped window settles in
        // instead of snapping onto the desktop at full strength; the
        // animation lives on the window and dies with it
        window->setWindowOpacity(0.0);
        const auto fadeIn = [window] {
            auto *anim = new QPropertyAnimation(window, "windowOpacity", window);
            anim->setDuration(140);
            anim->setEasingCurve(QEasingCurve::OutCubic);
            anim->setStartValue(0.0);
            anim->setEndValue(1.0);
            connect(anim, &QPropertyAnimation::finished, anim,
                    &QPropertyAnimation::deleteLater);
            anim->start();
        };
        const bool wayland = QGuiApplication::platformName()
                                 .startsWith(QLatin1String("wayland"));
        QPoint dropPos = QCursor::pos();
        const QPoint clientGrab = stripOrigin + QPoint(6 + grab.x(), grab.y());
        if (!wayland)
            window->setGeometry(QRect(dropPos - clientGrab, size));
        else
            // Registered before the window maps, so its windowAdded is
            // the new window's alone, never a same-captioned elder's
            placeWindowAtDrop(window, clientGrab);
        if (!wayland) {
            window->show();
            window->raise();
            window->activateWindow();
            fadeIn();
        } else {
            // Briefly: the script's listener must be the one that has run
            // before this window maps, or its arrival is never delivered
            // to it and the window keeps the compositor's own placement
            QTimer::singleShot(180, window, [window, fadeIn] {
                window->show();
                window->raise();
                window->activateWindow();
                fadeIn();
            });
        }
        if (loneTab) {
            m_absorbed = true;
            close();
        }
    }
}

void MainWindow::placeWindowAtDrop(MainWindow *window, const QPoint &grab)
{
    // Wayland clients cannot place themselves, so the compositor is asked
    // afterwards: a KWin script puts the window's client corner where the
    // drop implies — the grabbed point back under the cursor — found by
    // pid and caption, unloaded again once it has run. The script measures
    // this window's own frame-to-client offset as it goes, so no stored
    // guess at it (the measured drag offset is for carried windows, whose
    // frames the compositor counts differently) can put the window off
    // by the decoration's height, as a fixed offset did
    // Capture the global pointer in the compositor before the new window maps.
    const QString captionJson = QString::fromUtf8(
        QJsonDocument(QJsonArray{window->windowTitle()}).toJson(QJsonDocument::Compact));
    const QString quotedCaption = captionJson.mid(1, captionJson.size() - 2);

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    const QString pluginName = QStringLiteral("explorer-drop-place-%1-%2")
                                   .arg(QCoreApplication::applicationPid())
                                   .arg(QDateTime::currentMSecsSinceEpoch());
    const QString filePath = QStringLiteral("%1/%2.js").arg(dir, pluginName);
    // Listening for the next window added, with the windows already open
    // remembered and left alone: a same-captioned elder a pid-and-caption
    // match could move instead of this one never qualifies, whenever in
    // the race the script itself starts running
    const QString script = QStringLiteral(
                               "var done = false;"
                               "var seen = {};"
                               "var drop = workspace.cursorPos;"
                               "function place(w, isNew) {"
                               "  if (done || !w || w.pid !== %1 || w.caption !== %2) return;"
                               "  if (!isNew && seen[String(w.internalId)]) return;"
                               "  var cg = w.clientGeometry, fg = w.frameGeometry;"
                               "  w.frameGeometry = {x: drop.x - %3 - (cg.x - fg.x),"
                               "                   y: drop.y - %4 - (cg.y - fg.y),"
                               "                   width: fg.width, height: fg.height};"
                               "  done = true;"
                               "}"
                               "workspace.windowAdded.connect(function(w) { place(w, true); });"
                               "var ws0 = workspace.windowList();"
                               "for (var i = 0; i < ws0.length; i++) seen[String(ws0[i].internalId)] = true;"
                               "for (var j = 0; j < ws0.length; j++) place(ws0[j], false);")
                               .arg(QCoreApplication::applicationPid())
                               .arg(quotedCaption)
                               .arg(grab.x())
                               .arg(grab.y());

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    file.write(script.toUtf8());
    file.close();

    QDBusInterface kwin(QStringLiteral("org.kde.KWin"),
                        QStringLiteral("/Scripting"),
                        QStringLiteral("org.kde.kwin.Scripting"),
                        QDBusConnection::sessionBus());
    if (!kwin.isValid()) {
        QFile::remove(filePath);
        return;
    }
    // The session bus preserves message order on this connection.
    kwin.callWithArgumentList(QDBus::NoBlock, QStringLiteral("loadScript"), {filePath, pluginName});
    kwin.callWithArgumentList(QDBus::NoBlock, QStringLiteral("start"), {});
    QTimer::singleShot(900, [filePath, pluginName] {
        QDBusInterface kwin(QStringLiteral("org.kde.KWin"),
                            QStringLiteral("/Scripting"),
                            QStringLiteral("org.kde.kwin.Scripting"),
                            QDBusConnection::sessionBus());
        kwin.call(QStringLiteral("unloadScript"), pluginName);
        QFile::remove(filePath);
    });
}

void MainWindow::followPointer(QWidget *dragSource, const QPoint &hotSpot)
{
    QPointer<MainWindow> self(this);

    // Under X11 the window can be put under the pointer and the move handed to
    // the window manager, the button still being down
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (!isVisible()) {
            setGeometry(QRect(QCursor::pos() - hotSpot, size()));
            show();
        }
        if (QWindow *handle = windowHandle())
            handle->startSystemMove();
        return;
    }

    // Under Wayland a window cannot place itself, and the drag carries it
    // instead: Qt attaches the window its data names to the drag
    // (xdg-toplevel-drag), as QMainWindow does with a dock widget, so the
    // compositor keeps the hot spot under the pointer. Shown first, so the
    // window has its toplevel to attach and maps already attached, under the
    // pointer, as the drag runs
    if (!isVisible())
        show();
    QWindow *handle = windowHandle();
    if (!handle)
        return;

    const auto serialize = [](const auto &value) {
        QByteArray bytes;
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream << value;
        return bytes;
    };
    // KWin places the window by its frame, decoration and all, where the
    // protocol means the window's own corner, so the point is moved by the
    // decoration's size, measured below once the window is let go
    const QPoint framed = hotSpot + Settings::tabDragFrameOffset();
    auto *data = new QMimeData;
    data->setData(QStringLiteral("application/x-qt-mainwindowdrag-window"),
                  serialize(reinterpret_cast<qintptr>(handle)));
    data->setData(QStringLiteral("application/x-qt-mainwindowdrag-position"),
                  serialize(framed));
    // The current tab's name, for the ghost tab the window it is dropped
    // on draws where it would land, and for the drag's own picture below
    const QUrl url = tabUrl(m_currentTab);
    const QList<Crumb> crumbs = crumbsFor(url);
    const QString label = crumbs.isEmpty() ? windowTitle() : crumbs.last().label;

    // For a strip it is dropped on, which only takes it from this process
    QByteArray tab;
    {
        QDataStream stream(&tab, QIODevice::WriteOnly);
        stream << qint64(QCoreApplication::applicationPid()) << quintptr(this) << label;
    }
    data->setData(TabStrip::tabMimeType(), tab);

    auto *drag = new QDrag(dragSource);
    drag->setMimeData(data);
    // The window itself is what the compositor moves under the pointer
    // when it takes the toplevel drag. Where it does not, this picture of
    // the tab is what follows the pointer instead, so the tab being
    // carried is never invisible
    {
        const QPixmap pixmap = tabDragPixmap(url, label);
        drag->setPixmap(pixmap);
        drag->setHotSpot(QPoint(qBound(4, hotSpot.x() - 6, pixmap.width() - 4),
                                qBound(4, hotSpot.y(), pixmap.height() - 4)));
    }

    // The pointer only comes over the window once it is let go, which may be
    // seen before the drag has unwound
    m_dropHotSpot = framed;
    m_measureDrop = true;
    drag->exec(Qt::MoveAction);

    if (!self)
        return;
    QTimer::singleShot(kDropMeasureMs, self, [self] {
        if (self)
            self->m_measureDrop = false;
    });
    if (MainWindow *target = self->m_joinWindow.data()) {
        self->m_joinWindow.clear();
        target->adoptTabs(self, self->m_joinAt);
        return;
    }
    // Let go anywhere else, it stays where it was dropped
    self->raise();
    self->activateWindow();
}

MainWindow *MainWindow::windowFromTabDrag(const QMimeData *data)
{
    if (!data || !data->hasFormat(TabStrip::tabMimeType()))
        return nullptr;
    const QByteArray bytes = data->data(TabStrip::tabMimeType());
    QDataStream stream(bytes);
    qint64 pid = 0;
    quintptr address = 0;
    stream >> pid >> address;
    if (stream.status() != QDataStream::Ok || pid != QCoreApplication::applicationPid())
        return nullptr;
    // Only a window that is still open, never just an address
    for (MainWindow *window : std::as_const(g_windows)) {
        if (quintptr(window) == address)
            return window;
    }
    return nullptr;
}

bool MainWindow::stateFromTabDrag(const QMimeData *data, TabState *state)
{
    if (!data || !data->hasFormat(TabStrip::tabMimeType()) || !state)
        return false;
    QDataStream stream(data->data(TabStrip::tabMimeType()));
    qint64 pid = 0;
    quintptr address = 0;
    QString label;
    stream >> pid >> address >> label >> state->history >> state->historyIndex
        >> state->positions;
    if (stream.status() != QDataStream::Ok
        || pid != QCoreApplication::applicationPid() || state->history.isEmpty())
        return false;
    state->historyIndex = qBound(0, state->historyIndex, int(state->history.size()) - 1);
    return true;
}

void MainWindow::adoptTabs(MainWindow *source, int at)
{
    if (!source || source == this)
        return;
    source->saveCurrentTab();
    const QList<TabState> tabs = source->m_tabs;
    const int current = source->m_currentTab;
    at = qBound(0, at, int(m_tabs.size()));
    // All in first, the source's current tab brought forward once at the
    // end, rather than switching to each in turn while they land
    for (int i = 0; i < tabs.size(); ++i)
        insertTab(at + i, tabs.at(i), false);
    if (current >= 0 && current < tabs.size()) {
        switchToTab(at + current);
        if (m_tabStrip)
            m_tabStrip->flashRange(at, at + tabs.size() - 1);
    }
    source->m_absorbed = true;
    source->close();
    raise();
    activateWindow();
}

void MainWindow::moveTabToWindow(int index, MainWindow *target)
{
    if (!target || target == this || index < 0 || index >= m_tabs.size())
        return;

    // The only tab merges the whole window, as a drop of it does
    if (m_tabs.size() == 1) {
        target->adoptTabs(this, target->m_tabs.size());
        return;
    }

    const TabState state = takeTab(index);
    target->insertTab(target->m_tabs.size(), state, true);
    if (target->m_tabStrip) {
        const int last = target->m_tabs.size() - 1;
        target->m_tabStrip->flashRange(last, last);
    }
    target->raise();
    target->activateWindow();
}

void MainWindow::addOtherWindowsMenu(QMenu &menu, const QString &title,
                                     const std::function<void(MainWindow *)> &action)
{
    QMenu *sub = menu.addMenu(title);
    for (MainWindow *window : std::as_const(g_windows)) {
        if (window == this || !window->isVisible())
            continue;

        QString label = window->windowTitle();
        const QUrl url = window->tabUrl(window->m_currentTab);
        if (label.isEmpty())
            label = url.isLocalFile() ? url.toLocalFile() : url.toString();
        if (window->m_tabs.size() > 1)
            label += tr(" (%1 tabs)").arg(window->m_tabs.size());

        QPointer<MainWindow> target(window);
        sub->addAction(window->locationIcon(url), label, this, [target, action] {
            if (target)
                action(target.data());
        });
    }
    sub->setEnabled(!sub->actions().isEmpty());
}

void MainWindow::cycleTab(int step)
{
    const int count = m_tabs.size();
    if (count < 2)
        return;
    switchToTab(((m_currentTab + step) % count + count) % count);
}

void MainWindow::showTabContextMenu(int index, const QPoint &globalPos)
{
    QMenu menu(this);
    menu.addAction(m_actNewTab);
    if (index >= 0) {
        menu.addSeparator();
        menu.addAction(tr("Duplicate tab") + QLatin1Char('\t')
                           + QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K).toString(QKeySequence::NativeText),
                       this, [this, index] { duplicateTab(index); });
        addPathActions(menu, tabUrl(index));
        QAction *move = menu.addAction(tr("Move tab to new window"), this,
                                       [this, index] { moveTabToNewWindow(index); });
        move->setEnabled(m_tabs.size() > 1);
        if (g_windows.size() > 1) {
            addOtherWindowsMenu(menu, tr("Move tab to another window"),
                                 [this, index](MainWindow *target) {
                                     moveTabToWindow(index, target);
                                 });
        }
        menu.addSeparator();
        // The key shown but not bound, Ctrl+W being the window's own command
        menu.addAction(tr("Close tab") + QLatin1Char('\t')
                           + QKeySequence(Qt::CTRL | Qt::Key_W).toString(QKeySequence::NativeText),
                       this, [this, index] { closeTab(index); });
        QAction *others = menu.addAction(tr("Close other tabs"), this,
                                         [this, index] { closeOtherTabs(index); });
        others->setEnabled(m_tabs.size() > 1);
        QAction *left = menu.addAction(tr("Close tabs to the left"), this,
                                       [this, index] { closeTabsToLeft(index); });
        left->setEnabled(index > 0);
        QAction *right = menu.addAction(tr("Close tabs to the right"), this,
                                        [this, index] { closeTabsToRight(index); });
        right->setEnabled(index < m_tabs.size() - 1);
    } else if (g_windows.size() > 1) {
        // The empty part of the strip: another window's tabs can be taken
        // in whole from here, without a window having to be dragged over
        addOtherWindowsMenu(menu, tr("Merge another window into this one"),
                             [this](MainWindow *source) {
                                 adoptTabs(source, m_tabs.size());
                             });
    }
    menu.addSeparator();
    menu.addAction(m_actReopenTab);
    addClosedTabsMenu(&menu);
    menu.exec(globalPos);
}

void MainWindow::updateTabLabel(int index)
{
    if (!m_tabStrip || index < 0 || index >= m_tabStrip->count())
        return;
    const QUrl url = tabUrl(index);
    const QList<Crumb> crumbs = crumbsFor(url);
    const QString label = crumbs.isEmpty() ? tr("Computer") : crumbs.last().label;
    m_tabStrip->setTab(index, locationIcon(url), label,
                       url.isLocalFile() ? displayPath(url) : label);
}

void MainWindow::updateTabStripVisibility()
{
    if (!m_tabStrip)
        return;
    const bool shown = Settings::alwaysShowTabs() || m_tabs.size() > 1;
    if (m_tabStrip->isVisibleTo(m_navBar) != shown) {
        m_tabStrip->setVisible(shown);
        // The glass grows or shrinks with it, which the inset call follows
        m_navBar->updateGeometry();
    }
    QTimer::singleShot(0, this, &MainWindow::layoutNavigationJoin);
}

void MainWindow::layoutNavigationJoin()
{
    if (!m_navigationJoin)
        return;
    const int gap = contentsMargins().top() - m_navBar->height();
    if (gap <= 0 || gap > 4) {
        m_navigationJoin->hide();
        return;
    }
    const int left = contentsMargins().left();
    const int right = contentsMargins().right();
    m_navigationJoin->setGeometry(left, m_navBar->height(), width() - left - right, gap);
    m_navigationJoin->raise();
    m_navigationJoin->show();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    QTimer::singleShot(0, this, &MainWindow::layoutNavigationJoin);
    SessionStore::instance()->windowResized();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        QTimer::singleShot(0, this, &MainWindow::layoutNavigationJoin);
        if (m_captionButtons) {
            m_captionButtons->setVisible(!isFullScreen());
            m_captionButtons->update();
        }
        SessionStore::instance()->windowResized();
    }
    if (event->type() == QEvent::ActivationChange && m_captionButtons)
        for (QAbstractButton *button : m_captionButtons->findChildren<QAbstractButton *>())
            button->update();
}

void MainWindow::showMountDialog()
{
    MountDialog dialog(m_places->placesModel(), this);
    dialog.exec();
}

void MainWindow::openSystemApplication(const QStringList &desktopNames)
{
    if (!FileOps::openApplication(desktopNames, this))
        m_details->showMessage(tr("The program for this is not installed."));
}

void MainWindow::showAboutDialog()
{
    AboutDialog dialog(this);
    dialog.exec();
}

void MainWindow::showOptionsDialog(OptionsDialog::Tab tab)
{
    OptionsDialog dialog(this);
    dialog.showTab(tab);
    connect(&dialog, &OptionsDialog::historyCleared, this, [] {
        for (MainWindow *window : std::as_const(g_windows))
            window->m_searchHistory->setStringList({});
        refreshCollections(Locations::home());
    });

    // Every window, these being application settings, and the start menu once
    // for all of them
    connect(&dialog, &OptionsDialog::applied, this, [] {
        MenuEntries::apply(Settings::appMode());
        for (MainWindow *window : std::as_const(g_windows))
            window->applyOptions();
    });

    connect(&dialog, &OptionsDialog::applyViewToAllFolders, this, [this] {
        // This folder's view becomes the default, and clearing the remembered
        // ones is what extends it to folders that already had a preference.
        // The sort, grouping and column widths travel with the mode.
        const Settings::ViewMode mode = currentViewMode();
        Settings::clearRememberedViewModes();
        Settings::setDefaultViewMode(mode);
        Settings::setViewModeFor(currentUrl(), mode);
        const int sortColumn = m_model->sortColumn();
        const Qt::SortOrder sortOrder = m_model->sortOrder();
        const int groupColumn = m_fileView->groupColumn();
        const QByteArray header = m_fileView->headerState();
        Settings::setDefaultSortColumn(sortColumn);
        Settings::setDefaultSortOrder(int(sortOrder));
        Settings::setDefaultGroupColumn(groupColumn);
        Settings::setHeaderState(header);
        for (MainWindow *window : std::as_const(g_windows)) {
            if (window == this)
                continue;
            window->m_fileView->setHeaderState(header);
            window->m_fileView->setGroupColumn(groupColumn);
            window->m_fileView->sortBy(sortColumn, sortOrder);
        }
    });

    connect(&dialog, &OptionsDialog::resetAllFolders, this, [this] {
        Settings::clearRememberedViewModes();
        Settings::setDefaultSortColumn(-1);
        Settings::setDefaultGroupColumn(-1);
        for (MainWindow *window : std::as_const(g_windows)) {
            window->setViewMode(Settings::defaultViewMode());
            window->m_fileView->setGroupColumn(-1);
            window->m_fileView->sortBy(DirectoryModel::Name, Qt::AscendingOrder);
        }
    });

    dialog.exec();
}

void MainWindow::applyOptions()
{
    m_model->setShowHiddenFiles(Settings::showHiddenFiles());
    m_places->setShowHiddenFiles(Settings::showHiddenFiles());
    m_model->refreshDisplayNames();
    m_fileView->setCheckBoxesVisible(Settings::useCheckBoxes());
    m_fileView->setSingleClickToOpen(Settings::singleClickToOpen());

    // Only ever forces the bar on, hiding it snatching it from a user who had
    // just opened it themselves
    if (Settings::alwaysShowMenus())
        menuBar()->show();

    statusBar()->setVisible(Settings::showStatusBar());
    updateWindowTitle();
    updateStatusBar();

    // The menu actions are a second view of the same settings
    m_actShowHidden->setChecked(Settings::showHiddenFiles());
    m_actHideExtensions->setChecked(Settings::hideKnownExtensions());
    m_actUseCheckBoxes->setChecked(Settings::useCheckBoxes());

    refreshBranding();
    updateActionStates();
    updateNotification();
    updateTabStripVisibility();
    m_places->refresh();
    if (isCollectionView())
        reloadCollection();

    // A window left somewhere the new mode does not allow moves to where it
    // may be, and the strip says why
    const QUrl current = currentUrl();
    if (!locationForMode(current).matches(current, QUrl::StripTrailingSlash))
        navigateTo(current);
}

void MainWindow::showMapDriveDialog()
{
    MapDriveDialog dialog(m_places->placesModel(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    // Also the only way to find out whether the share is reachable, nothing
    // having been contacted yet and the prompt coming with the first listing
    m_places->refresh();
    navigateTo(dialog.mappedUrl());
}

void MainWindow::setViewMode(Settings::ViewMode mode)
{
    // Pages rather than items, so there is no view mode to change, and saving
    // one would make the Control Panel the default for every folder
    if (isControlPanelView() || isCollectionView())
        return;

    if (isComputerView()) {
        // For this page alone, a mode picked for drives not following the user
        // into folders
        m_computerView->setViewMode(mode);
        Settings::setViewModeFor(currentUrl(), mode);
        return;
    }

    m_fileView->setViewMode(mode);
    // Also the default for folders with no preference of their own
    Settings::setViewModeFor(currentUrl(), mode);
    Settings::setDefaultViewMode(mode);
}

void MainWindow::zoomViewMode(int angleDelta)
{
    // One notch of an ordinary mouse wheel, as Qt reports it
    const int notch = 120;

    // Anything finer than a notch is carried over, so a touchpad still gets
    // there eventually
    m_zoomRemainder += angleDelta;
    const int steps = m_zoomRemainder / notch;
    if (steps == 0)
        return;
    m_zoomRemainder -= steps * notch;
    zoomBySteps(steps);
}

void MainWindow::zoomBySteps(int steps)
{
    if (steps == 0)
        return;

    // The modes run largest first, so scrolling up walks the list backwards
    const Settings::ViewMode current = currentViewMode();
    const int first = int(Settings::ViewMode::ExtraLargeIcons);
    const int last = int(Settings::ViewMode::Content);
    const int next = qBound(first, int(current) - steps, last);
    if (next == int(current))
        return;

    setViewMode(Settings::ViewMode(next));
    // The menu ticks its own action group, where from the wheel there is none
    updateActionStates();
}

void MainWindow::resetZoom()
{
    const Settings::ViewMode mode = Settings::defaultViewMode();
    if (mode == currentViewMode())
        return;
    setViewMode(mode);
    updateActionStates();
}

void MainWindow::updateStatusBar()
{
    if (!m_statusLabel || !statusBar()->isVisible())
        return;

    const QList<KFileItem> selection = selectedItems();
    QString text;
    if (isComputerView()) {
        text = tr("%1 drives").arg(m_computerModel->rowCount());
    } else if (isCollectionView()) {
        text = tr("%1 items").arg(m_collection->count());
    } else {
        text = tr("%1 items").arg(m_model->rowCount());
    }
    if (!selection.isEmpty()) {
        qulonglong bytes = 0;
        for (const KFileItem &item : selection)
            bytes += qMax<qulonglong>(0, item.size());
        text += tr("    %1 item(s) selected    %2")
                    .arg(selection.size())
                    .arg(Win7Format::byteSize(bytes));
    }
    if (!m_freeSpace.isEmpty())
        text += QStringLiteral("    ") + m_freeSpace;
    m_statusLabel->setText(text);
}

void MainWindow::refreshBranding()
{
    m_model->refreshDisplayNames();
    setCrumbTrail(currentUrl());
    m_places->refresh();
    updateWindowTitle();

    // The Control Panel's pages are drawn with the names in them
    if (isControlPanelView())
        m_controlPanelView->showPath(m_controlPanelView->currentPath());
}

void MainWindow::updateListMessage()
{
    // Nothing to say while the loading page is up, while the drives are
    // showing, or when the folder failed to open
    if (isComputerView() || isCollectionView() || m_loading || m_lastLoadFailed || m_model->rowCount() > 0) {
        m_fileView->setStatusMessage(QString());
        return;
    }

    // An empty search result says something different from an empty folder
    const bool searching = Locations::isSearch(currentUrl())
                        || !m_searchBox->text().isEmpty();
    if (Locations::isBalooSearch(currentUrl()))
        m_fileView->setStatusMessage(tr("No indexed matches. Baloo may be disabled, out of date or missing this folder. Choose File Contents (scan) to search directly."));
    else if (QUrlQuery(currentUrl()).hasQueryItem(QStringLiteral("checkContent")))
        m_fileView->setStatusMessage(tr("No matches in names or readable text. For PDF and other documents, try Index only with Baloo enabled."));
    else if (searching)
        m_fileView->setStatusMessage(tr("No items match your search."));
    else
        m_fileView->setStatusMessage(tr("This folder is empty."));
}

void MainWindow::updateDetailsPane()
{
    if (isComputerView()) {
        const QModelIndex selected = m_computerView->selectedIndex();
        // With nothing selected Win7 describes the computer itself
        if (selected.isValid())
            m_details->showDrive(selected);
        else
            m_details->showComputer();
        return;
    }

    const QList<KFileItem> selection = selectedItems();
    if (!selection.isEmpty()) {
        m_details->showSelection(selection);
        return;
    }

    if (isCollectionView()) {
        m_details->showContent(locationIcon(currentUrl()), crumbsFor(currentUrl()).last().label,
                               tr("%1 items").arg(m_collection->count()));
        return;
    }

    // Before the pane is filled in, or a folder on another volume briefly
    // shows the previous figure
    updateFreeSpace();
    m_details->showFolderSummary(m_model->rowCount(), m_freeSpace);
}

void MainWindow::updateFreeSpace()
{
    const QUrl folder = currentUrl();

    // Only a real directory sits on a volume, anything else answering about
    // the wrong filesystem at best
    if (!folder.isLocalFile() || Locations::isSearch(folder)
        || Archives::isInsideArchive(folder)) {
        m_freeSpace.clear();
        return;
    }

    // Once per folder, the figure barely moving and the query not being free
    // on a network mount
    if (folder == m_freeSpaceUrl)
        return;
    m_freeSpaceUrl = folder;
    m_freeSpace.clear();

    if (m_freeSpaceJob)
        m_freeSpaceJob->kill();

    // Through a job rather than a direct query, which blocks on an unresponsive
    // mount and would freeze the window on every cleared selection
    KIO::FileSystemFreeSpaceJob *job = KIO::fileSystemFreeSpace(folder);
    m_freeSpaceJob = job;
    connect(job, &KJob::result, this, [this, job, folder] {
        if (job->error() || folder != m_freeSpaceUrl)
            return;   // navigated away while the job was running

        m_freeSpace = Win7Format::freeOf(job->availableSize(), job->size());
        updateStatusBar();
        // A selection made in the meantime owns the pane now
        if (selectedItems().isEmpty() && !isComputerView() && !isCollectionView())
            m_details->showFolderSummary(m_model->rowCount(), m_freeSpace);
    });
}

bool MainWindow::isFolderWritable(const QUrl &folder) const
{
    if (!folder.isLocalFile())
        return true;   // not our question to answer, KIO reports what it finds

    // Cached per folder, this being called on every selection change, which
    // during a rubber band drag is every mouse move, and the check can stall
    if (folder != m_writableUrl) {
        m_writableUrl = folder;
        m_writable = QFileInfo(folder.toLocalFile()).isWritable();
    }
    return m_writable;
}

void MainWindow::updateActionStates()
{
    const QList<KFileItem> selection = selectedItems();
    const bool any = !selection.isEmpty();
    const bool one = selection.size() == 1;
    // The Control Panel has no files either, so the file commands stand down
    // as they do on the drives page
    const bool controlPanel = isControlPanelView();
    const bool collection = isCollectionView();
    const bool computer = isComputerView() || controlPanel || collection;
    const bool trash = isTrashView();
    const QUrl folder = operationFolder();

    // The archive workers are read only, so everything that would write has to
    // stand down
    const bool readOnly = collection || Archives::isInsideArchive(folder);

    // Only what can be browsed, a file having no window of its own to open in
    const bool anyBrowsable = std::any_of(selection.cbegin(), selection.cend(),
                                          [](const KFileItem &item) {
        return item.isDir() || Archives::urlFor(item).isValid();
    });

    m_actOpen->setEnabled(any);
    m_actOpenNewTab->setEnabled(anyBrowsable && !trash);
    m_actOpenNewWindow->setEnabled(anyBrowsable && !trash);
    m_actOpenWith->setEnabled(any && !trash);
    m_actCut->setEnabled(any && !trash && !collection);
    m_actReveal->setEnabled(one && selection.first().url().isLocalFile());
    m_actCopy->setEnabled(any && !trash);
    m_shareButton->setEnabled(any && !trash);
    m_actCopyPath->setEnabled(any || currentUrl().isLocalFile());
    m_actCreateLink->setEnabled(any && !trash && folder.isLocalFile());
    m_actPaste->setEnabled(!computer && !trash && !readOnly && FileOps::canPaste());
    m_actDelete->setEnabled(any && !trash && !readOnly);
    m_actDeleteForever->setEnabled(any && !readOnly);
    // Win7 renames a whole selection at once, so this is not a single item
    m_actRename->setEnabled(any && !trash && !readOnly);
    m_newFileMenu->setEnabled(!computer && !trash && !readOnly);
    m_newButton->setEnabled(m_newFileMenu->isEnabled());
    m_actNewFolder->setEnabled(m_newFileMenu->isEnabled());
    m_computerCommands->setVisible(isComputerView());
    m_fileCommands->setVisible(!computer);
    m_actProperties->setEnabled(!computer || (collection && any));
    m_revealButton->setVisible(collection);
    m_sortButton->setVisible(!collection);
    m_viewButton->setVisible(!collection);
    m_groupGroup->setEnabled(!collection);
    m_sortAscending->setEnabled(!collection);
    m_sortDescending->setEnabled(!collection);
    m_actRestore->setEnabled(any && trash);
    m_actRestore->setVisible(trash);
    m_actRestoreAll->setEnabled(trash && m_model->rowCount() > 0);
    m_actRestoreAll->setVisible(trash);
    m_actEmptyTrash->setEnabled(trash || !computer);
    m_actSelectAll->setEnabled(!computer || collection);
    m_actInvertSelection->setEnabled(!computer || collection);
    m_actOpenTerminal->setEnabled(folder.isLocalFile());
    // The Control Panel's home page is as far up as it goes, as Computer is
    const bool controlPanelHome = controlPanel
        && Locations::controlPanelPage(currentUrl()).isEmpty();
    m_actUp->setEnabled(!isComputerView() && !controlPanelHome && !collection);
    m_actUndo->setEnabled(FileOps::isUndoAvailable());

    if (m_actGoControlPanel) {
        const bool turnedOff = Settings::appMode() == Settings::AppMode::ExplorerOnly;
        m_actGoControlPanel->setVisible(!turnedOff);
    }

    const bool archiveSelected = one && Archives::isBrowsable(selection.first());
    m_actExtract->setEnabled(archiveSelected || Archives::isInsideArchive(currentUrl()));

    // Only where the user cannot already write, or elevation becomes something
    // people click by reflex, and the admin worker is local only
    const bool alreadyAdmin = currentUrl().scheme() == QLatin1String("admin");
    m_actOpenAsAdmin->setEnabled(folder.isLocalFile() && !alreadyAdmin
                                 && !isFolderWritable(folder));

    // The modes apply to the drives page too, but not the ordering, this menu
    // being over the file list's columns while drives sort from their own
    const Settings::ViewMode mode = currentViewMode();
    for (QAction *action : m_viewModeGroup->actions()) {
        action->setEnabled(!controlPanel && !collection);
        action->setChecked(action->data().toInt() == int(mode));
    }
    for (QAction *action : m_sortGroup->actions()) {
        action->setEnabled(!computer);
        action->setChecked(action->data().toInt() == m_model->sortColumn());
    }
    m_sortAscending->setChecked(m_model->sortOrder() == Qt::AscendingOrder);
    m_sortDescending->setChecked(m_model->sortOrder() == Qt::DescendingOrder);
    updateStatusBar();
}

void MainWindow::activateIndex(const QModelIndex &index)
{
    const KFileItem item = m_model->itemForIndex(index);
    if (item.isNull())
        return;
    openItems({item});
}

void MainWindow::openInNewWindow(const QList<KFileItem> &items)
{
    // Only the things this application can browse, a file having no window of
    // its own to open in
    for (const KFileItem &item : items) {
        if (item.isDir()) {
            openNewWindow(item.url());
            continue;
        }
        const QUrl archive = Archives::urlFor(item);
        if (archive.isValid())
            openNewWindow(archive);
    }
}

void MainWindow::openItems(const QList<KFileItem> &items)
{
    // The setting that opens each folder in its own window, folders only
    const bool separateWindows = Settings::browseInNewWindow();

    for (const KFileItem &item : items) {
        if (item.isDir()) {
            if (separateWindows)
                openNewWindow(item.url());
            else
                navigateTo(item.url());
            continue;
        }

        noteFile(item.url());
        // Anything with no archive worker goes to the desktop's handler
        const QUrl archive = Archives::urlFor(item);
        if (archive.isValid()) {
            if (separateWindows)
                openNewWindow(archive);
            else
                navigateTo(archive);
            continue;
        }

        FileOps::openItem(item, this);
        const QUrl folder = currentUrl();
        if (folder.isLocalFile())
            FrequentFolders::instance()->noteUse(folder);
    }
}

void MainWindow::extractSelection()
{
    // Either an archive picked in the list, or the one being browsed
    const QList<KFileItem> selection = selectedItems();
    QUrl archive;
    if (selection.size() == 1 && Archives::isBrowsable(selection.first()))
        archive = Archives::urlFor(selection.first());
    else if (Archives::isInsideArchive(currentUrl()))
        archive = currentUrl();

    if (!archive.isValid())
        return;

    const QUrl archiveFile = Archives::archiveFileFor(archive);
    if (!archiveFile.isValid())
        return;

    // Windows suggests a folder beside the archive, named after it
    QString folder = archiveFile.fileName();
    const int dot = folder.lastIndexOf(QLatin1Char('.'));
    if (dot > 0)
        folder.truncate(dot);   // drop the extension
    const QString besideArchive = KIO::upUrl(archiveFile).toLocalFile();
    const QString suggested = besideArchive + QLatin1Char('/') + folder;

    bool ok = false;
    const QString destination = QInputDialog::getText(
        this, tr("Extract Compressed (Zipped) Folders"),
        tr("Files will be extracted to this folder:"), QLineEdit::Normal,
        suggested, &ok);
    if (!ok || destination.isEmpty())
        return;

    FileOps::extractArchive(archive, QUrl::fromLocalFile(destination), this);
}

void MainWindow::openAsAdministrator()
{
    const QString failure = openFolderAsAdministrator(operationFolder());
    if (!failure.isEmpty())
        m_details->showMessage(failure);
}

QString MainWindow::openFolderAsAdministrator(const QUrl &folder)
{
    if (!folder.isLocalFile())
        return tr("Only folders on this computer can be opened as "
                  "administrator.");

    // The admin worker is a separate package, and without this check its
    // absence surfaces as an unsupported protocol
    if (!KProtocolInfo::isKnownProtocol(QStringLiteral("admin")))
        return tr("Opening a folder as administrator needs kio-admin.");

    // A new window, since mixing an elevated view into the same history makes
    // it far too easy to lose track of which one is in front
    QUrl admin = folder;
    admin.setScheme(QStringLiteral("admin"));
    openNewWindow(admin);
    return {};
}

void MainWindow::reportListingFailure(int error, const QUrl &url)
{
    // Anything else is already in the details pane in KIO's own words
    if (!AccessDialogs::isPermissionError(error))
        return;

    const QUrl folder = url.isValid() ? url : currentUrl();
    const QString path = displayPath(folder);

    // Only where elevation could change the answer, an elevated view having
    // nothing above it and a server refusing on its own account, so both of
    // those get Windows' flat refusal instead
    const bool alreadyAdmin = folder.scheme() == QLatin1String("admin");
    if (alreadyAdmin || !folder.isLocalFile()) {
        AccessDialogs::showLocationUnavailable(this, path);
        return;
    }

    // Windows titles this one with the name of the folder that refused
    QString name = folder.fileName();
    if (name.isEmpty())
        name = path;
    // Windows ends the sequence with the same box whether the rights were
    // declined or simply not granted
    if (!AccessDialogs::askForAdminAccess(this, name)) {
        AccessDialogs::showLocationUnavailable(this, path);
        return;
    }

    // Aimed at the folder that refused rather than whatever this window ended
    // up showing
    const QString failure = openFolderAsAdministrator(folder);
    if (!failure.isEmpty())
        AccessDialogs::showLocationUnavailable(this, path, failure);
}

QString MainWindow::displayPath(const QUrl &url)
{
    // The worker's own location is plumbing, and nothing to put in a message
    QUrl local = url;
    if (local.scheme() == QLatin1String("admin"))
        local.setScheme(QStringLiteral("file"));
    return local.toDisplayString(QUrl::PreferLocalFile);
}

void MainWindow::handleDrop(QDropEvent *event, const QUrl &destination)
{
    if (!destination.isValid() || Locations::isComputer(destination)
        || Locations::isCollection(destination))
        return;

    // A release with the right button ends a right-button drag, and
    // Explorer asks before anything moves. The choice becomes the drop
    // action the job below then follows, so copy, move and link here are
    // the same job with three names.
    if (event->buttons() & Qt::RightButton) {
        QMenu menu(this);
        QAction *copy = menu.addAction(tr("Copy here"));
        QAction *move = menu.addAction(tr("Move here"));
        QAction *link = menu.addAction(tr("Create shortcuts here"));
        menu.addSeparator();
        QAction *cancel = menu.addAction(tr("Cancel"));
        QAction *picked = menu.exec(QCursor::pos());
        if (!picked || picked == cancel) {
            event->ignore();
            return;
        }
        event->setDropAction(picked == copy ? Qt::CopyAction
                              : picked == move ? Qt::MoveAction
                                               : Qt::LinkAction);
    }

    // The job performs the transfer and records it with the undo manager.
    // Ctrl, Shift and Alt during the drag itself already chose among copy,
    // move and link, against the actions the drag offered.
    FileOps::dropOn(event, destination, this);
}

void MainWindow::showContextMenu(const QPoint &globalPos, bool onItem)
{
    const QList<KFileItem> selection = selectedItems();
    updateActionStates();

    QMenu menu(this);

    // The views clear the selection when a click misses, so an empty selection
    // means the same as a click on the background
    if (onItem && !selection.isEmpty())
        buildItemContextMenu(menu, selection);
    else
        buildFolderContextMenu(menu);

    menu.exec(globalPos);
}

void MainWindow::buildItemContextMenu(QMenu &menu,
                                      const QList<KFileItem> &selection)
{
    menu.addAction(m_actOpen);
    if (m_actOpenNewTab->isEnabled() && !isTrashView())
        menu.addAction(m_actOpenNewTab);
    if (m_actOpenNewWindow->isEnabled() && !isTrashView())
        menu.addAction(m_actOpenNewWindow);

    const bool anyFiles = std::any_of(selection.cbegin(), selection.cend(),
                                      [](const KFileItem &item) { return !item.isDir(); });
    if (anyFiles) {
        // Also where installed service menus come from
        m_itemActions->setItemListProperties(
            KFileItemListProperties(KFileItemList(selection)));
        m_itemActions->insertOpenWithActionsTo(nullptr, &menu, {});
    }
    menu.addSeparator();

    if (isTrashView()) {
        menu.addAction(m_actRestore);
        menu.addAction(m_actDeleteForever);
        menu.addSeparator();
        menu.addAction(m_actProperties);
        return;
    }

    const auto urls = selectedUrls();
    const bool local = std::all_of(urls.cbegin(), urls.cend(),
                                   [](const QUrl &url) { return url.isLocalFile(); });
    if (local) {
        if (urls.size() == 1 && (isCollectionView() || Locations::isSearch(currentUrl())))
            menu.addAction(m_actReveal);
        if (urls.size() == 1 && selection.first().isDir()) {
            const QUrl folder = urls.first();
            if (m_places->isPinned(folder))
                menu.addAction(tr("Unpin from Quick access"), this,
                               [this, folder] { m_places->unpinFolder(folder); });
            else if (NavigationPane::canPinFolder(folder))
                menu.addAction(tr("Pin to Quick access"), this,
                               [this, folder] { m_places->pinFolder(folder); });
        } else if (std::none_of(selection.cbegin(), selection.cend(),
                                [](const KFileItem &item) { return item.isDir(); })) {
            QStringList paths;
            const auto favorites = Settings::favoriteFiles();
            bool allFavorites = true;
            for (const auto &url : urls) {
                const QString path = url.toLocalFile();
                paths.append(path);
                allFavorites &= favorites.contains(path);
            }
            menu.addAction(Aero::themeIcon({"favorites", "starred"}),
                           allFavorites ? tr("Remove from Favorites") : tr("Add to Favorites"),
                           this, [paths, allFavorites] {
                Settings::setFavoriteFiles(paths, !allFavorites);
                refreshCollections(Locations::home());
            });
            if (isCollectionView() && m_collection->recentSelected()) {
                menu.addAction(tr("Remove from Recent files"), this, [paths] {
                    Settings::forgetFiles(paths);
                    refreshCollections(Locations::home());
                });
            }
        }
        if (FileOps::canCompress()) {
            auto *compress = menu.addMenu(Aero::themeIcon({"application-zip", "package-x-generic"}),
                                          tr("Compress to"));
            const auto addFormat = [this, compress, &urls](const QString &name, const QString &format) {
                compress->addAction(name, this, [this, urls, format] {
                    if (!FileOps::compress(urls, this, format))
                        m_details->showMessage(tr("Creating an archive needs Ark."));
                });
            };
            addFormat(tr("ZIP file"), QStringLiteral("zip"));
            addFormat(tr("7z file"), QStringLiteral("7z"));
            addFormat(tr("TAR file"), QStringLiteral("tar"));
            compress->addSeparator();
            addFormat(tr("More options..."), {});
        }
        menu.addSeparator();
    }

    // Right above cut, where Win7's archive menu puts it
    if (selection.size() == 1 && Archives::isBrowsable(selection.first())) {
        menu.addAction(m_actExtract);
        menu.addSeparator();
    }

    if (!isCollectionView())
        menu.addAction(m_actCut);
    menu.addAction(m_actCopy);
    menu.addAction(m_actCopyPath);
    if (urls.size() == 1)
        addPathActions(menu, urls.first(), false);
    if (std::none_of(selection.begin(), selection.end(), [](const KFileItem &item) { return item.isDir(); }))
        RemoteFiles::addActions(menu, this, urls);
    addTransferMenus(menu, urls, !isCollectionView());
    if (isCollectionView()) {
        menu.addSeparator();
        menu.addAction(m_actProperties);
        return;
    }
    menu.addAction(m_actCreateLink);
    buildSendToMenu(menu.addMenu(tr("Send to")));

    menu.addSeparator();
    menu.addAction(m_actRename);
    menu.addAction(m_actDelete);

    if (selection.size() == 1 && selection.first().isDir()
        && selection.first().url().isLocalFile()) {
        const QUrl folder = selection.first().url();
        menu.addAction(tr("Disk usage"), this, [this, folder] {
            DiskUsageDialog dialog(folder, this);
            dialog.exec();
        });
    }

    menu.addSeparator();
    menu.addAction(m_actProperties);

    // Service menus attach to the selection, which a folder menu has none of
    m_itemActions->setItemListProperties(
        KFileItemListProperties(KFileItemList(selection)));
    m_itemActions->addActionsTo(&menu);
}

void MainWindow::buildFolderContextMenu(QMenu &menu)
{
    // Win7's order, arrangement, then clipboard, then what can be created
    QMenu *view = menu.addMenu(tr("View"));
    for (QAction *action : m_viewModeGroup->actions())
        view->addAction(action);

    buildSortMenu(*menu.addMenu(tr("Sort by")));

    QMenu *group = menu.addMenu(tr("Group by"));
    for (QAction *action : m_groupGroup->actions())
        group->addAction(action);

    menu.addAction(m_actRefresh);

    menu.addSeparator();
    menu.addAction(m_actPaste);

    menu.addSeparator();
    m_newFileMenu->setWorkingDirectory(operationFolder());
    m_newFileMenu->checkUpToDate();
    menu.addAction(m_newFileMenu);

    menu.addSeparator();
    menu.addAction(m_actSelectAll);
    menu.addAction(m_actInvertSelection);

    // Extracting the archive being browsed, from inside it
    if (Archives::isInsideArchive(currentUrl())) {
        menu.addSeparator();
        menu.addAction(m_actExtract);
    }

    if (operationFolder().isLocalFile()) {
        menu.addSeparator();
        const QUrl folder = operationFolder();
        addPathActions(menu, folder);
        menu.addAction(tr("Disk usage"), this, [this, folder] {
            DiskUsageDialog dialog(folder, this);
            dialog.exec();
        });
        menu.addAction(m_actOpenTerminal);
        // Only where it would help, offering it on a writable folder teaching
        // the user to reach for elevation by reflex
        if (m_actOpenAsAdmin->isEnabled())
            menu.addAction(m_actOpenAsAdmin);
    }

    if (isTrashView()) {
        menu.addSeparator();
        menu.addAction(m_actRestoreAll);
        menu.addAction(m_actEmptyTrash);
    }

    menu.addSeparator();
    menu.addAction(m_actProperties);
}

void MainWindow::showComputerContextMenu(const QUrl &url, const QPoint &globalPos)
{
    QMenu menu(this);

    const bool mounted = url.isValid();
    if (mounted) {
        menu.addAction(tr("Open"), this, [this, url] { navigateTo(url); });
        menu.addAction(tr("Open in new tab"), this,
                       [this, url] { openInNewTab(url, false); });
        menu.addAction(tr("Open in new window"), this,
                       [this, url] { openNewWindow(url); });
        menu.addSeparator();
    }

    // The same route the desktop's device notifier takes, the unmount, the
    // prompt and the reporting all belonging to the system beneath
    KFilePlacesModel *places = m_places->placesModel();
    const QModelIndex placeIndex = m_computerView->placeIndexFor(url);
    if (placeIndex.isValid()) {
        if (places->setupNeeded(placeIndex)) {
            menu.addAction(tr("Connect"), this,
                           [places, placeIndex] { places->requestSetup(placeIndex); });
        } else if (places->isDevice(placeIndex)) {
            // Never the drive the running system is on
            const QString mount = places->url(placeIndex).toLocalFile();
            if (QDir::cleanPath(mount) != QLatin1String("/")) {
                menu.addAction(tr("Eject"), this,
                               [places, placeIndex] { places->requestEject(placeIndex); });
                menu.addAction(tr("Disconnect"), this,
                               [places, placeIndex] { places->requestTeardown(placeIndex); });
            }
        }
        menu.addAction(tr("Rename..."), this, [this, places, placeIndex] {
            // The places model's label, the volume's own belonging to a
            // partition tool
            bool ok = false;
            const QString name = QInputDialog::getText(
                this, tr("Rename"), tr("Drive name:"), QLineEdit::Normal,
                places->text(placeIndex), &ok);
            if (ok && !name.isEmpty()) {
                places->editPlace(placeIndex, name, places->url(placeIndex),
                                  places->icon(placeIndex).name());
            }
        });
        menu.addSeparator();
    }

    menu.addAction(m_actConnectDrives);
    menu.addAction(m_actRefresh);

    buildSortMenu(*menu.addMenu(tr("Sort by")));

    if (mounted) {
        menu.addSeparator();
        if (url.isLocalFile()) {
            menu.addAction(tr("Disk usage"), this, [this, url] {
                DiskUsageDialog dialog(url, this);
                dialog.exec();
            });
        }
        menu.addAction(tr("Properties"), this, [this, url] {
            FileOps::showProperties({KFileItem(url)}, this);
        });
    }

    menu.exec(globalPos);
}

void MainWindow::buildSortMenu(QMenu &menu)
{
    if (!isComputerView()) {
        for (QAction *action : m_sortGroup->actions()) {
            action->setChecked(action->data().toInt() == m_model->sortColumn());
            menu.addAction(action);
        }
        m_sortAscending->setChecked(m_model->sortOrder() == Qt::AscendingOrder);
        m_sortDescending->setChecked(m_model->sortOrder() == Qt::DescendingOrder);
        menu.addSeparator();
        menu.addAction(m_sortAscending);
        menu.addAction(m_sortDescending);
        return;
    }

    const std::pair<const char *, ComputerModel::SortKey> keys[] = {
        {QT_TR_NOOP("Name"),       ComputerModel::SortByName},
        {QT_TR_NOOP("Total size"), ComputerModel::SortBySize},
        {QT_TR_NOOP("Free space"), ComputerModel::SortByFree},
    };
    for (const auto &[label, key] : keys) {
        QAction *action = menu.addAction(tr(label));
        action->setCheckable(true);
        action->setChecked(m_computerModel->sortKey() == key);
        connect(action, &QAction::triggered, this,
                [this, key] { m_computerModel->setSortKey(key); });
    }
}

void MainWindow::addTransferMenus(QMenu &menu, const QList<QUrl> &sources, bool allowMove)
{
    if (sources.isEmpty() || !std::all_of(sources.cbegin(), sources.cend(),
                                         [](const QUrl &url) { return url.isLocalFile(); }))
        return;

    for (bool move : {false, true}) {
        if (move && !allowMove)
            continue;
        QMenu *targets = menu.addMenu(move ? tr("Move to") : tr("Copy to"));
        // Build only the submenu the user actually opens. No filesystem
        // probes are needed to enumerate the open tabs and pinned folders.
        connect(targets, &QMenu::aboutToShow, this, [this, targets, sources, move] {
            targets->clear();
            targets->setToolTipsVisible(true);
            const TransferTargets destinations(sources);
            const auto transfer = [this, sources, move](const QUrl &target) {
                if (move)
                    FileOps::move(sources, target, this);
                else
                    FileOps::copy(sources, target, this);
            };
            QSet<QUrl> seen;
            const auto add = [&](const QList<QUrl> &folders, const QString &section) {
                bool first = true;
                for (const auto &url : folders) {
                    const QUrl target = url.adjusted(QUrl::NormalizePathSegments | QUrl::StripTrailingSlash);
                    if (seen.contains(target) || !destinations.accepts(target))
                        continue;
                    if (first) {
                        targets->addSection(section);
                        first = false;
                    }
                    seen.insert(target);
                    const QString path = target.toLocalFile();
                    QString label = targets->fontMetrics().elidedText(path, Qt::ElideMiddle, 390);
                    label.replace(QLatin1Char('&'), QStringLiteral("&&"));
                    auto *action = targets->addAction(FolderIcons::folder(target), label, this,
                                                       [transfer, target] { transfer(target); });
                    action->setToolTip(path);
                }
            };
            QList<QUrl> tabs;
            for (const auto *window : std::as_const(g_windows)) {
                for (int i = 0; i < window->m_tabs.size(); ++i)
                    tabs.append(window->tabUrl(i));
            }
            add(tabs, tr("Open tabs"));
            add(m_places->quickAccessFolders(), tr("Quick access"));
            if (!seen.isEmpty())
                targets->addSeparator();
            targets->addAction(tr("Choose folder..."), this, [this, sources, move, transfer, destinations] {
                const auto path = QFileDialog::getExistingDirectory(
                    this, move ? tr("Move to folder") : tr("Copy to folder"),
                    KIO::upUrl(sources.first()).toLocalFile());
                if (path.isEmpty())
                    return;
                const QUrl target = QUrl::fromLocalFile(path);
                if (destinations.accepts(target))
                    transfer(target);
                else
                    m_details->showMessage(tr("Choose a different folder outside the selected items."));
            });
        });
    }
}

void MainWindow::buildSendToMenu(QMenu *menu)
{
    const QList<QUrl> urls = selectedUrls();
    if (urls.isEmpty()) {
        menu->setEnabled(false);
        return;
    }

    // Local files only, the archiver working on paths rather than locations
    const bool allLocal = std::all_of(urls.cbegin(), urls.cend(),
                                      [](const QUrl &url) { return url.isLocalFile(); });
    if (allLocal && FileOps::canCompress()) {
        menu->addAction(Aero::themeIcon({"application-zip", "package-x-generic"}),
                        tr("Compressed (zipped) folder"), this, [this, urls] {
            if (!FileOps::compress(urls, this))
                m_details->showMessage(tr("Creating an archive needs Ark."));
        });
        menu->addSeparator();
    }

    const QString desktop = QStandardPaths::writableLocation(
        QStandardPaths::DesktopLocation);
    if (!desktop.isEmpty()) {
        menu->addAction(Aero::themeIcon({"user-desktop"}), tr("Desktop (create shortcut)"),
                        this, [this, urls, desktop] {
            FileOps::createLink(urls, QUrl::fromLocalFile(desktop), this);
        });
    }

    const std::pair<QStandardPaths::StandardLocation, const char *> folders[] = {
        {QStandardPaths::DocumentsLocation, "folder-documents"},
        {QStandardPaths::PicturesLocation,  "folder-pictures"},
        {QStandardPaths::MusicLocation,     "folder-music"},
    };
    for (const auto &[location, iconName] : folders) {
        const QString path = QStandardPaths::writableLocation(location);
        if (path.isEmpty())
            continue;
        const QUrl target = QUrl::fromLocalFile(path);
        menu->addAction(Aero::themeIcon({iconName, "folder"}), QDir(path).dirName(),
                        this, [this, urls, target] {
            FileOps::copy(urls, target, this);
        });
    }

    // Removable drives only
    bool separatorAdded = false;
    for (int row = 0; row < m_computerModel->rowCount(); ++row) {
        const QModelIndex index = m_computerModel->index(row, ComputerModel::Name);
        if (!index.data(ComputerModel::RemovableRole).toBool())
            continue;
        const QUrl target = index.data(ComputerModel::UrlRole).toUrl();
        if (!target.isValid())
            continue;
        if (!separatorAdded) {
            menu->addSeparator();
            separatorAdded = true;
        }
        menu->addAction(qvariant_cast<QIcon>(index.data(Qt::DecorationRole)),
                        index.data(Qt::DisplayRole).toString(), this,
                        [this, urls, target] { FileOps::copy(urls, target, this); });
    }
}

void MainWindow::selectOnArrival(const QList<QUrl> &urls)
{
    m_pendingSelection = urls;
    m_pendingRename = false;
    // Tried straight away too, a reveal for the folder already on screen having
    // nothing to wait for
    applyPendingSelection(!m_loading);
}

void MainWindow::applyPendingSelection(bool listingFinished)
{
    if (m_pendingSelection.isEmpty() || isComputerView())
        return;

    if (m_pendingRename) {
        // The new menu's case, straight into the rename editor once listed
        const QUrl target = m_pendingSelection.constFirst();
        if (!m_fileView->selectUrl(target, true)) {
            if (listingFinished)
                m_pendingSelection.clear();
            return;
        }
        m_pendingSelection.clear();
        m_pendingRename = false;
        return;
    }

    // A large listing arrives in chunks. Restoring a multi-file selection
    // once keeps the final chunk from replacing all the earlier ones.
    if (!listingFinished && m_pendingSelection.size() > 1)
        return;
    m_pendingSelection = m_fileView->selectUrls(m_pendingSelection);

    // Dropped once the listing ends, found or not, or a request left pending
    // hijacks the user's next selection
    if (listingFinished)
        m_pendingSelection.clear();
}

void MainWindow::selectRenamed(const QList<QUrl> &urls)
{
    // The lister hears of each rename a moment after its job has ended, so the
    // last few can still be listed under their old names here, and they are
    // all selected in one go once they are not, since selecting a second
    // batch replaces the first rather than adding to it
    m_awaitingRenamed = urls;
    selectRenamedIfListed();
}

void MainWindow::selectRenamedIfListed()
{
    if (m_awaitingRenamed.isEmpty())
        return;

    for (const QUrl &url : std::as_const(m_awaitingRenamed)) {
        if (!m_model->indexForUrl(url).isValid())
            return;
    }

    m_fileView->selectUrls(m_awaitingRenamed);
    m_awaitingRenamed.clear();
}

void MainWindow::renameSelection()
{
    const QList<KFileItem> selection = selectedItems();
    if (selection.isEmpty())
        return;

    // A rename over several files opens one editor and applies what it commits
    // to all of them, and they are remembered now since opening the editor
    // moves the current index
    m_batchRename.clear();
    if (selection.size() > 1)
        m_batchRename = selection;

    // The editor reports the new name rather than writing to the model, so the
    // rename goes through KIO and lands in the undo history
    m_fileView->renameItem(selection.first().url());
}

void MainWindow::applyRename(const QUrl &url, const QString &newName)
{
    const QList<KFileItem> batch = m_batchRename;
    m_batchRename.clear();

    // Checked against what was actually committed, so a batch left over from an
    // abandoned rename cannot capture the next single one
    const bool sameBatch = std::any_of(batch.cbegin(), batch.cend(),
                                       [&url](const KFileItem &item) {
        return item.url() == url;
    });

    bool renamed = false;
    if (batch.size() > 1 && sameBatch)
        renamed = FileOps::renameBatch(batch, newName, this);
    else
        renamed = FileOps::rename(url, newName, this);

    if (!renamed)
        m_fileView->selectUrl(url);
}

void MainWindow::createNewFolder()
{
    if (isComputerView())
        return;   // Computer is not a directory, so nothing can be created in it

    m_newFileMenu->setWorkingDirectory(operationFolder());
    m_newFileMenu->createDirectory();
}

QList<KFileItem> MainWindow::selectedItems() const
{
    if (m_selectionValid)
        return m_selection;

    // The drives page has devices for rows, and its indices bear no relation to
    // the directory model's
    m_selection.clear();
    if (isCollectionView()) {
        for (const auto &url : m_collection->selectedUrls())
            m_selection.append(KFileItem(url));
    } else if (m_fileView && !isComputerView() && !isControlPanelView())
        m_selection = m_model->itemsForIndexes(m_fileView->selectedIndexes());
    m_selectionValid = true;
    return m_selection;
}

void MainWindow::invalidateSelection()
{
    m_selectionValid = false;
    m_selection.clear();
}

QList<QUrl> MainWindow::selectedUrls() const
{
    QList<QUrl> urls;
    const QList<KFileItem> items = selectedItems();
    urls.reserve(items.size());
    for (const KFileItem &item : items)
        urls.append(item.url());
    return urls;
}

QUrl MainWindow::currentUrl() const
{
    if (m_historyIndex < 0)
        return {};
    return m_history.at(m_historyIndex);
}

Settings::ViewMode MainWindow::currentViewMode() const
{
    if (isComputerView())
        return m_computerView->viewMode();
    return m_fileView->viewMode();
}
