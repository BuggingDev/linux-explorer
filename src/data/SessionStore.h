#pragma once

#include <QJsonArray>
#include <QObject>
#include <QString>

#include <functional>

class QTimer;

// Folder Options' "Restore previous folder windows at logon": the folder
// windows and their tabs that were open when the session ended, opened again at
// the next logon by an autostart entry this keeps in step with the setting
//
// A logout closes every window before it ends the session, which looks just
// like the user closing them, so a closed window only leaves the file once this
// process has outlived the close by a while: the end of the session takes the
// process with it before then. Kept per login, what the last login left open
// waiting until it is restored, however often Explorer starts in between
class SessionStore : public QObject {
    Q_OBJECT

public:
    static SessionStore *instance();

    // Every open window as the file keeps it, asked for whenever it is written
    void setSnapshot(std::function<QJsonArray()> snapshot);

    // A window opened, went somewhere, or changed its tabs
    void windowsChanged();

    // A window resized or maximized, which also happens without the user
    void windowResized();

    // A window about to close, still among the open ones: whatever is waiting
    // to be written goes out now with the window in it
    void windowClosing();

    // A window gone, which leaves the file only once the process outlives it
    void windowClosed();

    // The windows the last login left open, handed out once; none with the
    // setting off
    QJsonArray takeLastSession();

    // After Folder Options changed the setting: the autostart entry and the
    // file follow it
    void settingChanged();

private:
    SessionStore();

    void load();
    void schedule(int delayMs);
    void write();
    void syncAutostart() const;
    QString filePath() const;
    static QString autostartPath();

    // What tells this login from the one before: the boot, logind's session
    // and when the display server made its socket
    static QString sessionId();

    std::function<QJsonArray()> m_snapshot;
    QString m_sessionId;
    QJsonArray m_lastSession;
    QTimer *m_timer = nullptr;

    // The write waiting is the late one after a close, which a user's own
    // change brings forward
    bool m_afterClose = false;

    // Something to write: nothing is, for a process that never had a window
    bool m_dirty = false;
};
