#pragma once

#include <QDir>
#include <QSet>
#include <QUrl>

// Compute exclusions once for a selection, even when many tabs are open.
// KIO still handles symlinks, permissions and name conflicts at transfer time.
class TransferTargets {
public:
    explicit TransferTargets(const QList<QUrl> &sources)
    {
        for (const auto &url : sources) {
            const QString path = QDir::cleanPath(url.toLocalFile());
            m_sources.insert(path);
            m_parents.insert(path.left(qMax(qsizetype(1), path.lastIndexOf(QLatin1Char('/')))));
        }
    }

    bool accepts(const QUrl &destination) const
    {
        if (!destination.isLocalFile() || m_sources.isEmpty())
            return false;
        QString path = QDir::cleanPath(destination.toLocalFile());
        if (!path.startsWith(QLatin1Char('/')) || m_parents.contains(path))
            return false;
        while (!m_sources.contains(path)) {
            if (path == QLatin1String("/"))
                return true;
            path.truncate(qMax(qsizetype(1), path.lastIndexOf(QLatin1Char('/'))));
        }
        return false;
    }

private:
    QSet<QString> m_sources;
    QSet<QString> m_parents;
};
