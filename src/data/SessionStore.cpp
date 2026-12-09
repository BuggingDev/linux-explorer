#include "SessionStore.h"

#include "Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

namespace {

// Changes settle for a moment before they are written
constexpr int kSaveDelayMs = 1000;

// A logout closes the windows and ends the session a few seconds later, and
// the process stays at least this long after its last window closes (main.cpp)
constexpr int kCloseDelayMs = 15000;

constexpr int kVersion = 1;

// The display server's socket, which it makes once as the login starts
QString displaySocket()
{
    const QString wayland = qEnvironmentVariable("WAYLAND_DISPLAY");
    if (!wayland.isEmpty()) {
        if (QDir::isAbsolutePath(wayland))
            return wayland;
        return qEnvironmentVariable("XDG_RUNTIME_DIR") + QLatin1Char('/') + wayland;
    }
    // ":1" and ":1.0" are both the socket X1
    const QString display = qEnvironmentVariable("DISPLAY");
    const int colon = display.lastIndexOf(QLatin1Char(':'));
    if (colon < 0)
        return {};
    return QStringLiteral("/tmp/.X11-unix/X")
        + display.mid(colon + 1).section(QLatin1Char('.'), 0, 0);
}

} // namespace

SessionStore *SessionStore::instance()
{
    static SessionStore *store = new SessionStore;
    return store;
}

SessionStore::SessionStore()
    : m_sessionId(sessionId())
    , m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &SessionStore::write);

    // A plain quit comes only after the last window closed and the process
    // outlived it, the user having closed them; the end of a session never
    // gets here, ending the process instead
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (m_dirty)
            write();
    });

    load();
    syncAutostart();
}

void SessionStore::setSnapshot(std::function<QJsonArray()> snapshot)
{
    m_snapshot = std::move(snapshot);
}

void SessionStore::windowsChanged()
{
    m_dirty = true;
    // Something the user did says the session goes on, so a close waiting to
    // be written is written with it
    m_afterClose = false;
    schedule(kSaveDelayMs);
}

void SessionStore::windowResized()
{
    m_dirty = true;
    // The late write after a close picks the new size up anyway
    if (!m_afterClose)
        schedule(kSaveDelayMs);
}

void SessionStore::windowClosing()
{
    if (m_timer->isActive() && !m_afterClose)
        write();
}

void SessionStore::windowClosed()
{
    m_dirty = true;
    m_afterClose = true;
    m_timer->start(kCloseDelayMs);
}

QJsonArray SessionStore::takeLastSession()
{
    if (!Settings::restoreFolderWindows())
        return {};
    const QJsonArray windows = m_lastSession;
    if (!windows.isEmpty()) {
        m_lastSession = QJsonArray();
        m_dirty = true;
        schedule(kSaveDelayMs);
    }
    return windows;
}

void SessionStore::settingChanged()
{
    syncAutostart();
    if (Settings::restoreFolderWindows()) {
        m_dirty = true;
        write();
        return;
    }
    m_timer->stop();
    m_afterClose = false;
    m_dirty = false;
    m_lastSession = QJsonArray();
    QFile::remove(filePath());
}

void SessionStore::load()
{
    QFile file(filePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    // Explorer started again within the same login carries on with what is
    // still waiting, and a new login takes what the last one left open
    if (root.value(QStringLiteral("session")).toString() == m_sessionId)
        m_lastSession = root.value(QStringLiteral("pending")).toArray();
    else
        m_lastSession = root.value(QStringLiteral("windows")).toArray();
}

void SessionStore::schedule(int delayMs)
{
    if (!m_timer->isActive() || m_timer->remainingTime() > delayMs)
        m_timer->start(delayMs);
}

void SessionStore::write()
{
    m_timer->stop();
    m_afterClose = false;
    if (!m_dirty)
        return;
    m_dirty = false;
    if (!Settings::restoreFolderWindows())
        return;

    QJsonObject root;
    root.insert(QStringLiteral("version"), kVersion);
    root.insert(QStringLiteral("session"), m_sessionId);
    root.insert(QStringLiteral("windows"), m_snapshot ? m_snapshot() : QJsonArray());
    if (!m_lastSession.isEmpty())
        root.insert(QStringLiteral("pending"), m_lastSession);

    const QString path = filePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.commit();
}

void SessionStore::syncAutostart() const
{
    const QString path = autostartPath();
    if (!Settings::restoreFolderWindows()) {
        if (QFileInfo::exists(path))
            QFile::remove(path);
        return;
    }

    // The program as it runs now, so the entry follows wherever it is installed
    QString program = QCoreApplication::applicationFilePath();
    if (program.contains(QLatin1Char(' ')))
        program = QLatin1Char('"') + program + QLatin1Char('"');
    const QByteArray entry = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Restore previous folder windows\n"
        "Comment=Opens the folder windows that were open when you last logged off\n"
        "Exec=%1 --restore\n"
        "Icon=system-file-manager\n"
        "NoDisplay=true\n"
        "X-KDE-autostart-phase=2\n").arg(program).toUtf8();

    QFile current(path);
    if (current.open(QIODevice::ReadOnly) && current.readAll() == entry)
        return;
    current.close();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(entry);
    file.commit();
}

QString SessionStore::filePath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/session.json");
}

QString SessionStore::autostartPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/autostart/linux-explorer-restore.desktop");
}

QString SessionStore::sessionId()
{
    QString id;
    QFile boot(QStringLiteral("/proc/sys/kernel/random/boot_id"));
    if (boot.open(QIODevice::ReadOnly))
        id = QString::fromLatin1(boot.readAll().trimmed());
    id += QLatin1Char('/') + qEnvironmentVariable("XDG_SESSION_ID");
    // The display server keeps its socket for the whole login, through a
    // restart of the compositor too, its wrapper holding the socket open
    const QFileInfo socket(displaySocket());
    if (socket.exists())
        id += QLatin1Char('/') + QString::number(socket.lastModified().toSecsSinceEpoch());
    return id;
}
