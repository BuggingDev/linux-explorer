#include "RemoteFiles.h"
#include "MainWindow.h"
#include "MessageBoxes.h"

#include <KIO/FileCopyJob>
#include <KJobWidgets>
#include <KProtocolManager>

#include <QApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <cstdio>
#include <memory>

namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("RemoteFiles", text);
}

QString root()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + QStringLiteral("/Offline");
}

QString copyPath(QUrl url)
{
    url.setPassword(QString());
    const QString id = QString::fromLatin1(QCryptographicHash::hash(
        url.toEncoded(), QCryptographicHash::Sha256).toHex().left(24));
    QString name = url.fileName();
    name.replace(QLatin1Char('/'), QLatin1Char('_'));
    while (name.toUtf8().size() > 220)
        name.remove(0, 1);
    return root() + QLatin1Char('/') + id + QLatin1Char('-') + name;
}

void offlineError(QWidget *window, const QString &reason)
{
    MessageBoxes::showError(window, tr("Offline files"), tr("Could not save the offline copy."), reason);
}

void download(QWidget *window, const QUrl &source, const QString &path)
{
    if (!RemoteFiles::offlineFolder(window).isValid())
        return;
    auto lock = std::make_shared<QLockFile>(path + QStringLiteral(".lock"));
    if (!lock->tryLock()) {
        offlineError(window, tr("Another transfer is using this file."));
        return;
    }
    // Stage on the same filesystem. A cancellation or failed refresh keeps the old file.
    auto stage = std::make_shared<QTemporaryDir>(root() + QStringLiteral("/.download-XXXXXX"));
    if (!stage->isValid()) {
        offlineError(window, stage->errorString());
        return;
    }
    const QString tmp = stage->filePath(QStringLiteral("data"));
    auto *job = KIO::file_copy(source, QUrl::fromLocalFile(tmp), 0600);
    KJobWidgets::setWindow(job, window);
    QObject::connect(job, &KJob::result, window, [window, stage, lock, tmp, path](KJob *result) {
        if (result->error()) {
            if (result->error() != KJob::KilledJobError)
                offlineError(window, result->errorString());
            return;
        }
        const QFileInfo target(path);
        const QFileInfo data(tmp);
        if (!data.isFile() || data.isSymLink() || target.isSymLink()
            || (target.exists() && target.permission(QFileDevice::WriteOwner))
            || !QFile::setPermissions(tmp, QFileDevice::ReadOwner)
            || std::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(path).constData()) != 0) {
            offlineError(window, tr("Check permissions and move any editable copy out of the offline folder."));
            return;
        }
        MessageBoxes::showInformation(window, tr("Offline files"), tr("Available offline."), path);
    });
}

const QString service = QStringLiteral("org.kde.kdeconnect");

void sendFiles(QWidget *window, const QString &device, const QList<QUrl> &urls)
{
    for (const QUrl &url : urls) {
        const QFileInfo info(url.toLocalFile());
        if (!info.isFile() || !info.isReadable() || info.isSymLink()) {
            MessageBoxes::showError(window, tr("Nearby sharing"), tr("Select readable local files."), info.filePath());
            return;
        }
    }
    for (const QUrl &url : urls) {
        auto request = QDBusMessage::createMethodCall(service, device + QStringLiteral("/share"),
            QStringLiteral("org.kde.kdeconnect.device.share"), QStringLiteral("shareUrl"));
        request << url.toString(QUrl::FullyEncoded);
        const QString fileName = QFileInfo(url.toLocalFile()).fileName();
        auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request), window);
        QObject::connect(pending, &QDBusPendingCallWatcher::finished, window, [window, pending, fileName] {
            pending->deleteLater();
            if (pending->isError())
                MessageBoxes::showError(window, tr("Nearby sharing"), tr("KDE Connect could not send the file."),
                                        pending->error().message());
            else
                MessageBoxes::showInformation(window, tr("Nearby sharing"),
                                              tr("Sent to the device."), fileName);
        });
    }
}

void fetchDevices(QMenu *menu, QWidget *window, const QList<QUrl> &urls, QAction *status, bool retry);

void nearby(QMenu *menu, QWidget *window, const QList<QUrl> &urls)
{
    menu->clear();
    auto *status = menu->addAction(tr("Looking for paired devices\u2026"));
    status->setEnabled(false);
    menu->addSeparator();
    menu->addAction(tr("Pair a device\u2026"), window, [window] {
        if (!QProcess::startDetached(QStringLiteral("kdeconnect-app"), QStringList{}))
            MessageBoxes::showInformation(window, tr("Nearby sharing"),
                tr("Install KDE Connect on both devices."),
                tr("Connect to the same network, then pair the devices in System Settings."));
    });
    fetchDevices(menu, window, urls, status, false);
}

// The daemon is normally autostarted with the session, but a session that
// began before KDE Connect was installed has none. Start it once and look
// again before declaring sharing unavailable.
void fetchDevices(QMenu *menu, QWidget *window, const QList<QUrl> &urls, QAction *status, bool retry)
{
    auto request = QDBusMessage::createMethodCall(service, QStringLiteral("/modules/kdeconnect"),
        QStringLiteral("org.kde.kdeconnect.daemon"), QStringLiteral("devices"));
    request << true << true; // reachable and paired
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 4000), status);
    QObject::connect(pending, &QDBusPendingCallWatcher::finished, status,
                     [menu, window, urls, status, retry, pending] {
        QDBusPendingReply<QStringList> reply = *pending;
        pending->deleteLater();
        if (reply.isError()) {
            const QString daemon = QStandardPaths::findExecutable(QStringLiteral("kdeconnectd"));
            if (daemon.isEmpty()) {
                status->setText(tr("KDE Connect is not installed"));
            } else if (!retry) {
                status->setText(tr("Starting KDE Connect\u2026"));
                QProcess::startDetached(daemon, {});
                QTimer::singleShot(900, status,
                                   [menu, window, urls, status] { fetchDevices(menu, window, urls, status, true); });
            } else {
                status->setText(tr("KDE Connect daemon unavailable"));
            }
            return;
        }
        if (reply.value().isEmpty()) {
            // Paired but unreachable devices are worth naming: "none
            // online" alone sends the user pairing again from scratch.
            auto paired = QDBusMessage::createMethodCall(service, QStringLiteral("/modules/kdeconnect"),
                QStringLiteral("org.kde.kdeconnect.daemon"), QStringLiteral("devices"));
            paired << false << true;
            auto *query = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(paired, 4000), status);
            QObject::connect(query, &QDBusPendingCallWatcher::finished, status, [status, query] {
                QDBusPendingReply<QStringList> answer = *query;
                query->deleteLater();
                const int offline = answer.isError() ? 0 : answer.value().size();
                status->setText(offline > 0
                    ? tr("%1 paired device(s) offline").arg(offline)
                    : tr("No paired devices"));
            });
            return;
        }
        status->setText(tr("Send to"));
        for (const auto &id : reply.value()) {
            const QString device = QStringLiteral("/modules/kdeconnect/devices/") + id;
            auto *action = new QAction(id, menu);
            menu->insertAction(menu->actions().last(), action);
            QObject::connect(action, &QAction::triggered, window, [=] { sendFiles(window, device, urls); });
            auto name = QDBusMessage::createMethodCall(service, device,
                QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
            name << QStringLiteral("org.kde.kdeconnect.device") << QStringLiteral("name");
            auto *query = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(name, 3000), action);
            QObject::connect(query, &QDBusPendingCallWatcher::finished, action, [action, query] {
                QDBusPendingReply<QDBusVariant> answer = *query;
                query->deleteLater();
                if (!answer.isError())
                    action->setText(answer.value().variant().toString().replace("&", "&&"));
            });
        }
    });
}

} // namespace

QUrl RemoteFiles::offlineFolder(QWidget *window)
{
    if (!QDir().mkpath(root()) || QFileInfo(root()).isSymLink()) {
        offlineError(window, root());
        return {};
    }
    return QUrl::fromLocalFile(root());
}

void RemoteFiles::addActions(QMenu &menu, QWidget *window, const QList<QUrl> &urls)
{
    if (urls.isEmpty())
        return;
    if (std::all_of(urls.begin(), urls.end(), [](const QUrl &url) { return url.isLocalFile(); })) {
        auto *devices = menu.addMenu(tr("Nearby sharing"));
        QObject::connect(devices, &QMenu::aboutToShow, devices, [=] { nearby(devices, window, urls); });
        return;
    }
    if (urls.size() != 1)
        return;
    const QUrl url = urls.first();
    const QStringList schemes = { "webdav", "webdavs", "smb", "sftp", "ftp", "ftps", "gdrive", "onedrive" };
    if (!schemes.contains(url.scheme()) || url.fileName().isEmpty() || !KProtocolManager::supportsReading(url))
        return;
    const QString path = copyPath(url);
    const QFileInfo local(path);
    const bool saved = local.isFile() && !local.isSymLink();
    auto *offline = menu.addMenu(saved ? tr("Available offline") : tr("Online only"));
    offline->addAction(saved ? tr("Refresh offline copy") : tr("Keep offline"), window,
                       [=] { download(window, url, path); });
    if (!saved)
        return;
    offline->addAction(tr("Show offline copy"), window, [=] {
        MainWindow::openWindow(QUrl::fromLocalFile(root()), {QUrl::fromLocalFile(path)});
    });
    offline->addAction(tr("Free up space…"), window, [=] {
        if (QMessageBox::question(window, tr("Offline files"),
                tr("Remove this local copy? The remote file will stay unchanged.")) != QMessageBox::Yes)
            return;
        QLockFile lock(path + QStringLiteral(".lock"));
        if (!lock.tryLock() || QFileInfo(root()).isSymLink() || QFileInfo(path).isSymLink()
            || QFileInfo(path).permission(QFileDevice::WriteOwner)
            || !QFile::remove(path))
            MessageBoxes::showError(window, tr("Offline files"), tr("Could not remove the local copy."), path);
    });
}
