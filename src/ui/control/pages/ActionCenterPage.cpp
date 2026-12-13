#include "ui/control/pages/ActionCenterPage.h"
#include "ui/control/Commands.h"
#include "data/control/ConfFile.h"
#include "ui/control/IconHelper.h"
#include "ui/control/Win7Ui.h"
#include "data/control/Branding.h"

#include <QScrollArea>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFrame>
#include <QFont>
#include <QFile>
#include <QDateTime>
#include <QLocale>
#include <QPushButton>
#include <QStandardPaths>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include "aero/palette.h"

namespace ControlPanel {

using Win7::ClickableWidget;

// Data gathering
ActionCenterPage::AcInfo ActionCenterPage::gatherInfo()
{
    AcInfo ac;

    ac.firewallSetting = readConfField(QStringLiteral("/etc/ufw/ufw.conf"),
                                       QStringLiteral("ENABLED")).trimmed().toLower();

    // "Spyware and unwanted software protection" maps to an on-demand scanner.
    // ClamAV is the ubiquitous Linux one; report it when its binary is present
    if (!QStandardPaths::findExecutable(QStringLiteral("clamscan")).isEmpty()) {
        ac.avPresent = true;
        ac.avName = QStringLiteral("ClamAV");
    }

    // UAC maps to polkit: administrative actions prompt for authentication when
    // a polkit authority is registered on the system bus (it always is on KDE)
    if (auto *iface = QDBusConnection::systemBus().interface())
        ac.uacOn = iface->isServiceRegistered(
            QStringLiteral("org.freedesktop.PolicyKit1"));

    return ac;
}

// Sidebar
QList<SidebarLink> ActionCenterPage::sidebarLinks()
{
    return {
        Nav::command("Notification settings", kcm("kcm_notifications")),
        Nav::command("User accounts", kcm("kcm_users")),
        Nav::to("View performance information", PageId::Performance),
    };
}

QList<SidebarLink> ActionCenterPage::sidebarSeeAlso()
{
    return {
        // Timeshift is the usual snapshot front end; without it the launcher
        // says so rather than the link doing nothing
        Nav::command("Backup and Restore",
                     {QStringLiteral("timeshift-gtk")}),
        Nav::to("Linux Update", PageId::LinuxUpdate),
        Nav::to("Performance Information and Tools", PageId::Performance),
    };
}

using Win7::wrappedLabel;

// Status row
QWidget *ActionCenterPage::buildStatusRow(const QString &item,
                                          const QString &state,
                                          const QString &description)
{
    auto *row = new QWidget;
    row->setStyleSheet("background: transparent;");
    auto *column = new QVBoxLayout(row);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(2);

    // Top line: bold item name on the left, state right-aligned
    auto *topH = new QHBoxLayout;
    topH->setContentsMargins(0, 0, 0, 0);
    topH->setSpacing(8);

    auto *name = new QLabel(item);
    Aero::setPointSize(name, 9);
    name->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
        .arg(QLatin1String(Aero::Palette::Text)));
    topH->addWidget(name, 0, Qt::AlignVCenter);
    topH->addStretch(1);

    auto *stateLabel = new QLabel(state);
    Aero::setPointSize(stateLabel, 9);
    stateLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
        .arg(QLatin1String(Aero::Palette::Text)));
    topH->addWidget(stateLabel, 0, Qt::AlignRight | Qt::AlignVCenter);
    column->addLayout(topH);

    // Description sits indented under the item name, as in the reference
    auto *desc = wrappedLabel(description);
    desc->setContentsMargins(18, 0, 0, 0);
    column->addWidget(desc);

    return row;
}

// Collapsible section
QWidget *ActionCenterPage::buildSection(const QString &title, bool expanded,
                                        QWidget *rows)
{
    auto *panel = new QWidget;
    panel->setStyleSheet("background: transparent;");
    auto *panelV = new QVBoxLayout(panel);
    panelV->setContentsMargins(0, 0, 0, 0);
    panelV->setSpacing(0);

    // Header strip: blue section title on the left, a round-ish chevron on the
    // right. The whole strip is clickable and toggles the rows below it
    auto *header = new ClickableWidget;
    header->setStyleSheet("background: transparent;");
    header->setCursor(Qt::PointingHandCursor);
    header->setMinimumHeight(36);
    auto *headerH = new QHBoxLayout(header);
    headerH->setContentsMargins(0, 4, 8, 4);
    headerH->setSpacing(0);

    headerH->addWidget(Aero::label(title, 13, "#1A5FB4"), 0, Qt::AlignVCenter);
    headerH->addStretch(1);

    // The shared round Aero expander. The whole header strip is the click
    // target, so the button itself lets clicks fall through to it
    auto *chevron = new Aero::ChevronButton;
    // The whole header strip takes the click, so this lets it through
    chevron->setAttribute(Qt::WA_TransparentForMouseEvents);
    chevron->setChecked(expanded);
    headerH->addWidget(chevron, 0, Qt::AlignVCenter);
    panelV->addWidget(header);

    // Thin separator directly under the header, always visible
    panelV->addWidget(Aero::hairline("#DCDCDC"));

    // Body carries a left inset so the rows line up under the title text
    rows->setContentsMargins(2, 12, 2, 12);
    panelV->addWidget(rows);

    // Clicking the header expands/collapses the rows and flips the chevron,
    // matching the Windows Action Center sections
    auto applyState = [rows, chevron](bool open) {
        rows->setVisible(open);
        chevron->setChecked(open);
    };
    applyState(expanded);
    chevron->setAccessibleName(title);
    chevron->setFocusPolicy(Qt::StrongFocus);
    connect(chevron, &QToolButton::clicked, this, [rows, applyState] { applyState(rows->isHidden()); });
    header->onClick = [rows, applyState] { applyState(rows->isHidden()); };

    return panel;
}

// Bottom troubleshooting / recovery task
QWidget *ActionCenterPage::buildBottomTask(
    std::initializer_list<const char *> iconNames,
    const QString &title, const QString &description, const QString &program)
{
    auto *widget = new QWidget;
    widget->setStyleSheet("background: transparent;");
    auto *row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);

    auto *icon = new QLabel;
    icon->setFixedSize(40, 40);
    icon->setPixmap(Aero::themeIcon(iconNames).pixmap(38, 38));
    icon->setStyleSheet("background: transparent;");
    row->addWidget(icon, 0, Qt::AlignTop);

    auto *col = new QVBoxLayout;
    col->setContentsMargins(0, 2, 0, 0);
    col->setSpacing(2);
    auto *button = new QPushButton(title);
    button->setFlat(true);
    connect(button, &QPushButton::clicked, this, [this, program] { launchDetached(this, {program}); });
    col->addWidget(button, 0, Qt::AlignLeft);
    col->addWidget(wrappedLabel(description));
    row->addLayout(col, 1);

    return widget;
}

// Page
ActionCenterPage::ActionCenterPage(QScrollArea *sidebar, QWidget *parent)
    : QWidget(parent)
{
    const AcInfo info = gatherInfo();

    // Windows 7 lays the content out at a fixed width and leaves the rest of
    // the window blank on the right rather than stretching to fill it
    auto *contentV = Win7::pageScaffold(this, sidebar, /*bottomMargin=*/20,
                                        /*fixedWidth=*/700);

    // Page heading
    contentV->addWidget(
        Win7::pageTitle("Review recent messages and resolve problems", 13));
    contentV->addSpacing(8);

    auto *blurb = wrappedLabel(
        tr("Last checked %1. Configuration and installed tools do not prove active protection.")
            .arg(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat)));
    contentV->addWidget(blurb);
    contentV->addSpacing(14);

    const QString unknown = QLocale().language() == QLocale::Turkish
        ? QStringLiteral("Doğrulanamadı") : tr("Not verified");
    auto *security = new QWidget;
    auto *rows = new QVBoxLayout(security);
    const auto firewall = info.firewallSetting == "yes" ? tr("Configured on")
        : info.firewallSetting == "no" ? tr("Configured off") : unknown;
    rows->addWidget(buildStatusRow(tr("Firewall configuration"), firewall,
        tr("Source: /etc/ufw/ufw.conf (ENABLED). Active rules were not checked.")));
    rows->addWidget(buildStatusRow(tr("On-demand scanner"),
        info.avPresent ? tr("%1 installed").arg(info.avName) : unknown,
        tr("Source: clamscan on PATH. Real-time scanning is not checked.")));
    rows->addWidget(buildStatusRow(tr("Authorization service"),
        info.uacOn ? tr("Registered") : unknown,
        tr("Source: org.freedesktop.PolicyKit1 on the system bus.")));
    rows->addWidget(buildStatusRow(tr("Internet security settings"), unknown,
        tr("No system-wide browser policy provider is configured in Action Center.")));
    contentV->addWidget(buildSection(tr("Security"), true, security));

    auto *maintenance = new QWidget;
    auto *checks = new QVBoxLayout(maintenance);
    checks->addWidget(buildStatusRow(tr("Updates and automatic installation"), unknown,
        tr("No package manager status was queried. Open Linux Update to check for updates.")));
    checks->addWidget(buildStatusRow(tr("Backup"), unknown,
        tr("No backup history provider is connected. Check the last successful backup in your backup tool.")));
    checks->addWidget(buildStatusRow(tr("Problem reporting and maintenance"), unknown,
        tr("No diagnostic service is connected to Action Center.")));
    contentV->addWidget(buildSection(tr("Maintenance"), true, maintenance));
    contentV->addSpacing(24);

    // Bottom "If you don't see your problem listed"
    auto *bottomIntro = wrappedLabel(
        "If you don't see your problem listed, try one of these:");
    contentV->addWidget(bottomIntro);
    contentV->addSpacing(12);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(40);
    bottomRow->addWidget(buildBottomTask(
        {"tools-report-bug", "system-run", "preferences-system"},
        tr("System logs"), tr("Inspect recent system messages"), QStringLiteral("ksystemlog")), 0, Qt::AlignTop);
    bottomRow->addWidget(buildBottomTask(
        {"document-revert", "chronometer", "system-reboot"},
        tr("Recovery"), tr("Open Timeshift snapshots"), QStringLiteral("timeshift-gtk")), 0,
        Qt::AlignTop);
    bottomRow->addStretch(1);
    contentV->addLayout(bottomRow);

    contentV->addStretch(1);
}

} // namespace ControlPanel
