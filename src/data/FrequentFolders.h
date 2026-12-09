#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>

class QTimer;

// The folders Explorer is used in most, listed in Favorites after the pinned
// ones as Windows 10 and 11 list them under Quick access, and scored the way
// Windows describes scoring them: each use adds to a folder's score, scores
// fade with time, and a folder shows once its score passes a threshold
//
// One per process, every window reading and writing the same list, kept in the
// user's data folder so it outlives the session
class FrequentFolders : public QObject {
    Q_OBJECT

public:
    static FrequentFolders *instance();

    // A folder the user stayed in, or opened a file from. A quick pass through
    // on the way somewhere else is not a use, so the window only reports a
    // folder it stayed on for a moment
    void noteUse(const QUrl &folder);

    // Most used first, at most the given count, leaving out the given paths and
    // any folder that has since gone
    QList<QUrl> top(int count, const QSet<QString> &excludedPaths) const;

    // Remove from Favorites: kept off the list until the history is cleared
    void remove(const QUrl &folder);

    // Folder Options' Clear, which also forgets what was removed
    void clear();

    // Every pane looks at the list again, after the setting that shows it changed
    void refreshViews();

Q_SIGNALS:
    // Only when the folders that would show have changed, or their order
    void changed();

private:
    FrequentFolders();

    struct Entry {
        double score = 0;
        qint64 stamp = 0;     // seconds since the epoch, when score was set
        bool removed = false;
    };

    // The score as it stands now, after fading since it was last set
    static double currentScore(const Entry &entry, qint64 now);

    // Every folder above the threshold, most used first
    QStringList ranked() const;

    void load();
    void scheduleSave();
    void save() const;
    QString filePath() const;

    QHash<QString, Entry> m_entries;
    QTimer *m_saveTimer = nullptr;
};
