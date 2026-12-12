#pragma once

#include "ViewPosition.h"

#include <QUrl>
#include <QWidget>

#include <atomic>
#include <memory>

class GalleryModel;
class QAbstractItemView;
class QComboBox;
class QLabel;
class QListView;
class QTreeWidget;

// Home and Gallery list references to local files. Neither is a KIO destination.
class CollectionView : public QWidget {
    Q_OBJECT
public:
    explicit CollectionView(QWidget *parent = nullptr);
    ~CollectionView() override;

    void showLocation(const QUrl &url, const QList<QUrl> &folders);
    void leave();
    void setFilter(const QString &text);
    ViewPosition position() const;
    void restorePosition(const ViewPosition &position);
    QList<QUrl> selectedUrls() const;
    bool recentSelected() const;
    int count() const;
    void selectAll();
    void invertSelection();

Q_SIGNALS:
    void activated(const QUrl &url);
    void selectionChanged();
    void menuRequested(const QPoint &globalPos);
    void foldersChanged();

private:
    void loadHome(const QList<QUrl> &folders);
    void loadGallery();
    void manageFolders();
    QAbstractItemView *view() const;

    QTreeWidget *m_home;
    QWidget *m_galleryTools;
    QComboBox *m_month;
    QListView *m_gallery;
    GalleryModel *m_photos;
    QLabel *m_message;
    bool m_inGallery = false;
    int m_count = 0;
    QString m_filter;
    ViewPosition m_pending;
    std::shared_ptr<std::atomic_bool> m_cancel;
};
