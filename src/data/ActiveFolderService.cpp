#include "ActiveFolderService.h"
#include "MainWindow.h"

QString ActiveFolderService::objectPath()
{
    return QStringLiteral("/io/github/actuallyaridan/LinuxExplorer");
}

QVariantMap ActiveFolderService::ActiveFolder() const
{
    return MainWindow::activeFolder();
}

void ActiveFolderService::RestoreSession()
{
    MainWindow::restoreSession();
}
