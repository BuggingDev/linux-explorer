#pragma once

#include <QList>
#include <QUrl>

class QMenu;
class QWidget;

namespace RemoteFiles {
QUrl offlineFolder(QWidget *window);
void addActions(QMenu &menu, QWidget *window, const QList<QUrl> &urls);
}
