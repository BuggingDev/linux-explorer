#include "FrequentFolders.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace {

// A use counts for half as much a week later
constexpr double kHalfLifeSeconds = 7.0 * 24 * 3600;

// Two uses close together, or three over a couple of weeks, put a folder on
// the list, and it drops off again after a few weeks of not being used
constexpr double kShowThreshold = 1.95;

// Uses this close together are one use, so going back and forth between two
// folders does not race them up the list
constexpr qint64 kRepeatSeconds = 120;

// Plenty for ten on show, and the rest are the ones fading out
constexpr int kMaxEntries = 300;

// Below this a folder is as good as forgotten and is dropped from the file
constexpr double kForgetBelow = 0.05;

constexpr int kSaveDelayMs = 2000;

qint64 now()
{
    return QDateTime::currentSecsSinceEpoch();
}

QString pathFor(const QUrl &url)
{
    if (!url.isLocalFile())
        return {};
    const QString path = QDir::cleanPath(url.toLocalFile());
    if (path.isEmpty() || path == QLatin1String("/"))
        return {};
    return path;
}

} // namespace

FrequentFolders *FrequentFolders::instance()
{
    static FrequentFolders *store = new FrequentFolders;
    return store;
}

FrequentFolders::FrequentFolders()
    : m_saveTimer(new QTimer(this))
{
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(kSaveDelayMs);
    connect(m_saveTimer, &QTimer::timeout, this, [this] { save(); });
    // Closing the last window inside the delay would otherwise lose the use
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (m_saveTimer->isActive()) {
            m_saveTimer->stop();
            save();
        }
    });
    load();
}

double FrequentFolders::currentScore(const Entry &entry, qint64 at)
{
    const double age = double(qMax<qint64>(0, at - entry.stamp));
    return entry.score * std::pow(0.5, age / kHalfLifeSeconds);
}

QStringList FrequentFolders::ranked() const
{
    const qint64 at = now();
    QList<QPair<double, QString>> scored;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        if (it->removed)
            continue;
        const double score = currentScore(*it, at);
        if (score >= kShowThreshold)
            scored.append({score, it.key()});
    }
    std::sort(scored.begin(), scored.end(), [](const auto &a, const auto &b) {
        if (a.first != b.first)
            return a.first > b.first;
        return a.second < b.second;
    });
    QStringList paths;
    paths.reserve(scored.size());
    for (const auto &entry : std::as_const(scored))
        paths.append(entry.second);
    return paths;
}

void FrequentFolders::noteUse(const QUrl &folder)
{
    const QString path = pathFor(folder);
    if (path.isEmpty())
        return;

    const qint64 at = now();
    Entry &entry = m_entries[path];
    if (entry.removed)
        return;
    if (entry.score > 0 && at - entry.stamp < kRepeatSeconds)
        return;

    const QStringList before = ranked();
    entry.score = currentScore(entry, at) + 1.0;
    entry.stamp = at;

    // The least used go first once the file is full
    if (m_entries.size() > kMaxEntries) {
        QList<QPair<double, QString>> scored;
        for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
            if (!it->removed)
                scored.append({currentScore(*it, at), it.key()});
        }
        std::sort(scored.begin(), scored.end());
        for (int i = 0; i < scored.size() && m_entries.size() > kMaxEntries; ++i) {
            if (scored.at(i).second != path)
                m_entries.remove(scored.at(i).second);
        }
    }

    scheduleSave();
    if (ranked() != before)
        Q_EMIT changed();
}

QList<QUrl> FrequentFolders::top(int count, const QSet<QString> &excludedPaths) const
{
    QList<QUrl> folders;
    const QStringList paths = ranked();
    for (const QString &path : paths) {
        if (folders.size() >= count)
            break;
        if (excludedPaths.contains(path))
            continue;
        // Gone, or on a drive that is not connected, so not worth a row
        if (!QFileInfo(path).isDir())
            continue;
        folders.append(QUrl::fromLocalFile(path));
    }
    return folders;
}

void FrequentFolders::remove(const QUrl &folder)
{
    const QString path = pathFor(folder);
    if (path.isEmpty())
        return;
    Entry &entry = m_entries[path];
    entry.removed = true;
    entry.score = 0;
    entry.stamp = now();
    scheduleSave();
    Q_EMIT changed();
}

void FrequentFolders::clear()
{
    m_entries.clear();
    m_saveTimer->stop();
    save();
    Q_EMIT changed();
}

void FrequentFolders::refreshViews()
{
    Q_EMIT changed();
}

QString FrequentFolders::filePath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/frequent-folders.json");
}

void FrequentFolders::load()
{
    QFile file(filePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonArray folders = root.value(QStringLiteral("folders")).toArray();
    for (const QJsonValue &value : folders) {
        const QJsonObject object = value.toObject();
        const QString path = object.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            continue;
        Entry entry;
        entry.score = object.value(QStringLiteral("score")).toDouble();
        entry.stamp = qint64(object.value(QStringLiteral("stamp")).toDouble());
        entry.removed = object.value(QStringLiteral("removed")).toBool();
        m_entries.insert(path, entry);
    }
}

void FrequentFolders::scheduleSave()
{
    m_saveTimer->start();
}

void FrequentFolders::save() const
{
    const qint64 at = now();
    QJsonArray folders;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        // Faded out entirely, and only a removal is worth keeping at no score
        if (!it->removed && currentScore(*it, at) < kForgetBelow)
            continue;
        QJsonObject object;
        object.insert(QStringLiteral("path"), it.key());
        object.insert(QStringLiteral("score"), it->score);
        object.insert(QStringLiteral("stamp"), double(it->stamp));
        if (it->removed)
            object.insert(QStringLiteral("removed"), true);
        folders.append(object);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("folders"), folders);

    const QString path = filePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.commit();
}
