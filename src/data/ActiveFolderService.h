#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

// Explorer's own interface, exported by the primary instance at its own name.
// For a launcher opened over Explorer, such as Run7: which folder the user is
// in and what is selected there, so "this folder" can mean something to it.
// For a second Explorer: the logon's request to restore the folder windows.
class ActiveFolderService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.actuallyaridan.LinuxExplorer")

public:
    using QObject::QObject;

    static QString objectPath();

public Q_SLOTS:
    // "folder" and "selected", local paths; empty when no Explorer window had
    // the focus a moment ago
    QVariantMap ActiveFolder() const;

    // explorer --restore started while this instance was already running
    void RestoreSession();
};
