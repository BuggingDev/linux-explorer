#pragma once

#include <QIcon>
#include <QList>
#include <QString>
#include <QTimer>
#include <QWidget>

class QMimeData;
class QDropEvent;

// The row of folder tabs on the window's glass above the address bar.
//
// Painted here rather than by QTabBar, whose tabs come from the style and whose
// dragged tab is a snapshot the style draws, out of reach of anything set on
// the bar itself
class TabStrip : public QWidget {
    Q_OBJECT

public:
    explicit TabStrip(QWidget *parent = nullptr);

    static constexpr int kHeight = 32;

    int count() const;
    int currentIndex() const;

    // Moves the highlight without reporting it, the window being the one that
    // asked for it
    void setCurrentIndex(int index);

    void insertTab(int index, const QIcon &icon, const QString &text,
                   const QString &toolTip);
    void removeTab(int index);
    void setTab(int index, const QIcon &icon, const QString &text,
                const QString &toolTip);

    // Where a tab held at the given point, relative to its own left edge and
    // the strip's top, is held once it is the only tab of a strip
    static QPoint loneTabPoint(const QPoint &grab);

    // Outlines the given tabs briefly, for the ones a merge just brought
    // in, so the eye lands where the new tabs appeared
    void flashRange(int first, int last);

    // A tab being dragged between windows, as data a strip can take
    static QString tabMimeType();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    // The user picked a tab, by clicking it or resting a drag on it
    void tabClicked(int index);
    void closeRequested(int index);
    void newTabRequested();
    void tabMoved(int from, int to);

    // The index is -1 for the empty part of the strip
    void contextMenuRequested(int index, const QPoint &globalPos);

    // The event is still live, and has to be used before returning
    void tabDropped(QDropEvent *event, int index);

    // A tab dragged off the strip, to become a window of its own. The grab is
    // where the pointer holds the tab, from its left edge and the strip's top
    void tearOffRequested(int index, const QPoint &grab);

    // The only tab dragged, which moves the window as Windows 11 does. The
    // point is where it was pressed, in the strip's coordinates
    void windowDragRequested(const QPoint &pressPos);

    // Another window's tab let go on this strip, to go in at the given place.
    // The event is still live, and has to be used before returning
    void tabWindowDropped(QDropEvent *event, int at);

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    struct Tab {
        QIcon icon;
        QString text;
        QString toolTip;
    };

    // The room the tabs share, with the new tab button kept out of it
    int available() const;
    int tabWidth() const;
    bool overflowing() const;
    void clampScroll();
    void ensureVisible(int index);

    // Where the tab sits in the row, before a drag moves the selected one
    QRect slotRect(int index) const;
    QRect tabRect(int index) const;
    QRect closeRect(int index) const;
    QRect newTabRect() const;
    QRect overflowRect() const;
    void showOpenTabs();
    bool closeShown(int index) const;

    // The tab under the point, -1 for none
    int tabAt(const QPoint &pos) const;

    // Where a tab let go at this x goes in, from 0 to the count
    int insertionAt(int x) const;

    void paintTab(QPainter &painter, int index, const QRect &rect) const;
    void paintClose(QPainter &painter, const QRect &rect, bool selected,
                    bool hot, bool pressed, qreal fade) const;

    // Lightweight motion, painted from offsets eased on one timer that
    // only runs while something is still moving: tabs displaced by a
    // reorder glide home, a tab being put in grows into its slot, the
    // drop ghost slides to where it would land, and a close cross
    // fades with the tab it belongs to. Nothing animates at rest
    void startAnim();
    void animTick();
    bool animSettled() const;
    void paintButton(QPainter &painter, const QRect &rect, bool overflow) const;

    void updateHover(const QPoint &pos);
    void endDrag();

    // Reorders the dragged tab to where the pointer at dragX puts it
    void moveDraggedTab();
    // One strip-width step towards the drag's edge, while it rests there
    void edgeScrollStep();

    // The dragged tab's name, as the window carrying it put it in the
    // drag's data for the ghost tab to wear
    QString dragLabel(const QMimeData *data) const;

    QList<Tab> m_tabs;
    int m_current = -1;

    // Scrolled in pixels once the tabs no longer fit at their smallest
    int m_scroll = 0;

    int m_hover = -1;
    bool m_hoverClose = false;
    bool m_hoverNew = false;
    bool m_hoverOverflow = false;
    int m_pressedClose = -1;
    bool m_pressedNew = false;

    // A left press on a tab, which turns into a drag once the pointer moves
    int m_pressIndex = -1;
    // Runs only while a tab drag rests in an edge zone of an overflowing
    // strip, stepping the strip sideways under the held tab
    QTimer m_edgeTimer;
    int m_edgeDirection = 0;
    QPoint m_pressPos;
    bool m_dragging = false;
    int m_dragX = 0;
    int m_dragOffset = 0;

    // Resting a file drag on a tab switches to it, as Windows does
    QTimer m_dropSwitch;
    int m_dropIndex = -1;

    // Resting another window's drag on this strip raises this window, so
    // the strip it would land on is not the one hidden behind the drag
    QTimer m_raiseTimer;

    // Where another window's tab would go in, marked while it is dragged over
    int m_insertAt = -1;

    // The name the dragged tab carries into its ghost, and the pulse that
    // keeps the ghost breathing while it is on offer
    QString m_dragLabel;
    QTimer m_pulseTimer;
    bool m_pulseOn = false;

    // Tabs a merge just brought in, outlined until the timer runs out
    int m_flashFirst = -1;
    int m_flashLast = -1;
    QTimer m_flashTimer;

    // Per-tab animation state, parallel to m_tabs: how far the tab is
    // drawn from its slot, how much of it has grown in, and how far
    // its close cross has faded in
    QList<qreal> m_glide;
    QList<qreal> m_open;
    QList<qreal> m_closeFade;

    // The drop ghost's eased left edge, or -1 when no ghost is shown
    qreal m_ghostX = -1;
    QTimer m_animTimer;
};
