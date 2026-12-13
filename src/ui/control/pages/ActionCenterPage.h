#pragma once

#include <QWidget>
#include <QString>
#include <QStringList>
#include "ui/control/PageId.h"

class QScrollArea;
class QVBoxLayout;

namespace ControlPanel {

// The "Action Center" detail page, a Linux-flavoured take on the Windows 7
// "Review recent messages and resolve problems" screen
//
// Like the Windows original it groups status into two collapsible sections,
// Security and Maintenance, each a stack of "item / state / description" rows
// with the state ("On"/"Off"/"OK"/…) right-aligned. The rows that map to a real
// Linux facility are filled from live state read the same cheap, root-free way
// the other pages use (ufw config for the firewall, an antivirus binary probe,
// the polkit authority for UAC). Missing evidence is shown explicitly.
class ActionCenterPage : public QWidget {
    Q_OBJECT

public:
    explicit ActionCenterPage(QScrollArea *sidebar, QWidget *parent = nullptr);

    // Left-nav entries shown by MainWindow's subpage sidebar
    static QList<SidebarLink> sidebarLinks();
    static QList<SidebarLink> sidebarSeeAlso();

private:
    // Live facts backing the Security rows, gathered once in the constructor
    struct AcInfo {
        QString firewallSetting;
        // An on-demand scanner (ClamAV) is installed
        bool    avPresent  = false;
        // Display name of that scanner
        QString avName;
        // A polkit authority is on the bus
        bool    uacOn      = false;
    };

    static AcInfo gatherInfo();

    // Builds one collapsible section (Security / Maintenance). `rows` is the
    // pre-populated body; the returned frame carries the clickable blue header
    // with the chevron that shows/hides that body
    QWidget *buildSection(const QString &title, bool expanded, QWidget *rows);

    QWidget *buildStatusRow(const QString &item,
                            const QString &state,
                            const QString &description);

    // The bottom "If you don't see your problem listed" icon + text pair
    QWidget *buildBottomTask(std::initializer_list<const char *> iconNames,
                             const QString &title,
                             const QString &description,
                             const QString &program);
};

} // namespace ControlPanel
