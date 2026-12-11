#pragma once

#include "aero/taskdialog.h"

#include <QUrl>

#include <atomic>
#include <memory>

class QLabel;
class QTreeWidget;

// Where a folder's space went, folder by folder and file by file, biggest
// first and with Win7's capacity bar against the whole: the disk usage
// view Windows never had. The walk runs off the UI thread and can be
// abandoned by closing the dialog
class DiskUsageDialog : public Aero::TaskDialog {
    Q_OBJECT

public:
    explicit DiskUsageDialog(const QUrl &folder, QWidget *parent = nullptr);
    ~DiskUsageDialog() override;

    // The scanned total, for the bar delegate's percentages
    qint64 totalSize() const { return m_total; }

private:
    void startScan();

    QUrl m_folder;
    QTreeWidget *m_tree = nullptr;
    QLabel *m_status = nullptr;
    qint64 m_total = 0;
    bool m_cancelled = false;

    // Shared with the worker, so closing the dialog can stop the walk
    std::shared_ptr<std::atomic<bool>> m_stop = std::make_shared<std::atomic<bool>>(false);
};
