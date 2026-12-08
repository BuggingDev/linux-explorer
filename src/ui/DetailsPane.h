#pragma once

#include <QList>
#include <QModelIndex>
#include <QWidget>

#include <KFileItem>

#include <AeroQt/infostrip.h>

class QGridLayout;
class QLabel;

// Win7's details pane along the bottom, summarising the folder when nothing is
// selected and the selection when something is
class DetailsPane : public QWidget {
    Q_OBJECT

public:
    // One "Label: value" pair, or the capacity bar where percentUsed is set
    struct Property {
        QString label;
        QString value;
        int percentUsed = -1;
    };

    explicit DetailsPane(QWidget *parent = nullptr);

    // The free space line is empty for anything with no volume behind it
    void showFolderSummary(int itemCount, const QString &freeSpace = QString());
    void showSelection(const QList<KFileItem> &items);

    // A drive model index, whose figures are model roles rather than anything
    // a file item reports
    void showDrive(const QModelIndex &index);

    // The Computer window with nothing selected: the computer's name, its
    // workgroup, processor and memory
    void showComputer();

    // Win7's Explorer has no status bar, so listing errors land here
    void showMessage(const QString &message);

    // Anything else, such as a Control Panel list's summary, which Win7 also
    // shows in this pane
    void showContent(const QIcon &icon, const QString &primary,
                     const QString &secondary = QString());

    // The name over a second line, then the pairs two to a column, labels
    // right-aligned before their values, as Win7 lays out a drive or the
    // computer
    void showProperties(const QIcon &icon, const QString &name, const QString &secondary,
                        const QList<Property> &properties);

private:
    void setIcon(const QIcon &icon);
    void clearProperties();

    // Win7's pane: 53px tall with a 48px icon 16px from the left
    static constexpr int kPaneHeight = 53;
    static constexpr int kIconSize = 48;

    Aero::InfoStrip *m_strip;
    QLabel *m_icon = nullptr;
    QLabel *m_primary = nullptr;
    QLabel *m_secondary = nullptr;
    // The name and its second line in the first column, the pairs after it
    QGridLayout *m_grid = nullptr;
    QList<QWidget *> m_propertyWidgets;
};
