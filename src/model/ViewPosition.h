#pragma once

#include <QDataStream>
#include <QList>
#include <QUrl>

// In-memory browsing state, also carried by a tab dragged between windows.
// The session file only stores locations, never selections or live filters.
//
// Beyond where the list was scrolled, the folder's own view: the sort it
// was under, the grouping it wore and the column widths the header had.
// The folder mode itself is remembered per folder in Settings; -1 and -2
// mark an unset sort and group so a position taken before the idea existed
// restores nothing rather than something.
struct ViewPosition {
    QString filter;
    QList<QUrl> selection;
    int scroll = -1;
    int month = 0;
    int sortColumn = -1;
    int sortOrder = -1;     // Qt::SortOrder as an int, -1 unset
    int groupColumn = -2;   // -1 is (None), -2 is unset
    QByteArray headerState; // column order, widths and visibility

    friend QDataStream &operator<<(QDataStream &out, const ViewPosition &value)
    {
        return out << value.filter << value.selection << value.scroll << value.month
                   << value.sortColumn << value.sortOrder << value.groupColumn
                   << value.headerState;
    }

    friend QDataStream &operator>>(QDataStream &in, ViewPosition &value)
    {
        return in >> value.filter >> value.selection >> value.scroll >> value.month
                   >> value.sortColumn >> value.sortOrder >> value.groupColumn
                   >> value.headerState;
    }
};
