#include "TabStrip.h"

#include "aero/text.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHelpEvent>
#include <QLinearGradient>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>

namespace {

// Lined up with the back button at the start of the address row above
constexpr int kLeftMargin = 4;
constexpr int kRightMargin = 6;

// Windows 11 stops growing its tabs at about this width, and below the
// smallest the row scrolls instead of squeezing the names to nothing
constexpr int kMaxTabWidth = 200;
constexpr int kMinTabWidth = 72;
constexpr int kTabGap = 2;

// The selected tab stands two pixels taller than the rest, as on Windows 7
constexpr int kInactiveTop = 4;
constexpr int kSelectedTop = 2;

constexpr int kNewTabWidth = 28;
constexpr int kNewTabTop = 6;

constexpr int kCloseSize = 14;
constexpr int kIconSize = 16;
constexpr int kPadding = 6;
constexpr int kRadius = 3;

// Below this a tab has no room for a close button unless it is the selected one
constexpr int kCloseMinWidth = 96;

// How far off the strip a dragged tab has to go to come away as a window
constexpr int kTearDistance = 28;

// How long a file drag has to rest on a tab before it switches to it
constexpr int kDropSwitchDelay = 600;

// Windows 7's tab control colours, the resting tabs left partly see-through so
// the glass behind them still shows as it does through Internet Explorer's
const QColor kIdleBorder(58, 72, 92, 150);
const QColor kIdleTop(255, 255, 255, 200);
const QColor kIdleBottom(222, 231, 243, 175);
const QColor kHotBorder(60, 127, 177, 230);
const QColor kHotTop(234, 246, 253, 240);
const QColor kHotMid(217, 240, 252, 240);
const QColor kHotLow(190, 230, 253, 240);
const QColor kHotBottom(167, 217, 245, 240);
const QColor kBevel(255, 255, 255, 150);
const QColor kText(0x1E, 0x1E, 0x1E);

// The top row of the command bar's artwork, which the selected tab runs into
const QColor kSelectedFillTop(255, 255, 255);
const QColor kSelectedFillBottom(250, 252, 253);
const QColor kSelectedBorder(0x8E, 0x9D, 0xB0);

// A tab's outline, open at the bottom where it meets the bar or the command bar
QPainterPath tabOutline(const QRectF &r)
{
    QPainterPath path;
    path.moveTo(r.left(), r.bottom());
    path.lineTo(r.left(), r.top() + kRadius);
    path.quadTo(r.left(), r.top(), r.left() + kRadius, r.top());
    path.lineTo(r.right() - kRadius, r.top());
    path.quadTo(r.right(), r.top(), r.right(), r.top() + kRadius);
    path.lineTo(r.right(), r.bottom());
    return path;
}

QPainterPath tabShape(const QRectF &r)
{
    QPainterPath path = tabOutline(r);
    path.closeSubpath();
    return path;
}

} // namespace

TabStrip::TabStrip(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(kHeight);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    Aero::setPointSize(this, 9);

    m_dropSwitch.setSingleShot(true);
    m_dropSwitch.setInterval(kDropSwitchDelay);
    connect(&m_dropSwitch, &QTimer::timeout, this, [this] {
        if (m_dropIndex < 0 || m_dropIndex >= m_tabs.size() || m_dropIndex == m_current)
            return;
        m_current = m_dropIndex;
        update();
        Q_EMIT tabClicked(m_current);
        Q_EMIT currentTabMoved();
    });
}

QSize TabStrip::sizeHint() const
{
    return QSize(kLeftMargin + kMaxTabWidth + kNewTabWidth + kRightMargin, kHeight);
}

QSize TabStrip::minimumSizeHint() const
{
    return QSize(kLeftMargin + kMinTabWidth + kNewTabWidth + kRightMargin, kHeight);
}

int TabStrip::count() const
{
    return m_tabs.size();
}

int TabStrip::currentIndex() const
{
    return m_current;
}

void TabStrip::setCurrentIndex(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    m_current = index;
    ensureVisible(index);
    update();
    Q_EMIT currentTabMoved();
}

void TabStrip::insertTab(int index, const QIcon &icon, const QString &text,
                         const QString &toolTip)
{
    index = qBound(0, index, int(m_tabs.size()));
    m_tabs.insert(index, Tab{icon, text, toolTip});
    if (m_current < 0)
        m_current = 0;
    else if (index <= m_current && m_tabs.size() > 1)
        ++m_current;
    clampScroll();
    update();
    Q_EMIT currentTabMoved();
}

void TabStrip::removeTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    endDrag();
    m_tabs.removeAt(index);
    if (m_tabs.isEmpty())
        m_current = -1;
    else if (index < m_current || m_current >= m_tabs.size())
        m_current = qMax(0, m_current - 1);
    m_hover = -1;
    clampScroll();
    update();
    Q_EMIT currentTabMoved();
}

void TabStrip::setTab(int index, const QIcon &icon, const QString &text,
                      const QString &toolTip)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    m_tabs[index] = Tab{icon, text, toolTip};
    update();
}

QColor TabStrip::selectedFill()
{
    return kSelectedFillBottom;
}

QColor TabStrip::selectedBorder()
{
    return kSelectedBorder;
}

QPoint TabStrip::loneTabPoint(const QPoint &grab)
{
    // A lone tab is as wide as tabs get, so a grab past the end of a narrow tab
    // is pulled in, and one on the close button moves off it
    const int x = qBound(kPadding, grab.x(), kMaxTabWidth - kTabGap - kCloseSize - kPadding);
    const int y = qBound(kSelectedTop + 1, grab.y(), kHeight - 2);
    return QPoint(kLeftMargin + x, y);
}

QString TabStrip::tabMimeType()
{
    return QStringLiteral("application/x-linux-explorer-tab");
}

int TabStrip::available() const
{
    return qMax(0, width() - kLeftMargin - kRightMargin - kNewTabWidth - kTabGap);
}

int TabStrip::tabWidth() const
{
    if (m_tabs.isEmpty())
        return kMaxTabWidth;
    return qBound(kMinTabWidth, available() / int(m_tabs.size()), kMaxTabWidth);
}

bool TabStrip::overflowing() const
{
    return tabWidth() * m_tabs.size() > available();
}

void TabStrip::clampScroll()
{
    const int excess = tabWidth() * int(m_tabs.size()) - available();
    m_scroll = qBound(0, m_scroll, qMax(0, excess));
}

void TabStrip::ensureVisible(int index)
{
    if (!overflowing()) {
        m_scroll = 0;
        return;
    }
    const int w = tabWidth();
    const int left = index * w;
    if (left < m_scroll)
        m_scroll = left;
    else if (left + w > m_scroll + available())
        m_scroll = left + w - available();
    clampScroll();
}

QRect TabStrip::slotRect(int index) const
{
    const int w = tabWidth();
    const int x = kLeftMargin + index * w - m_scroll;
    const int top = index == m_current ? kSelectedTop : kInactiveTop;
    return QRect(x, top, w - kTabGap, kHeight - top);
}

QRect TabStrip::tabRect(int index) const
{
    QRect rect = slotRect(index);
    if (m_dragging && index == m_pressIndex) {
        const int left = qBound(kLeftMargin, m_dragX - m_dragOffset,
                                kLeftMargin + qMax(0, available() - tabWidth()));
        rect.moveLeft(left);
    }
    return rect;
}

QRect TabStrip::currentTabRect() const
{
    if (m_current < 0)
        return {};
    return tabRect(m_current);
}

QRect TabStrip::closeRect(int index) const
{
    const QRect r = tabRect(index);
    return QRect(r.right() - 3 - kCloseSize, r.top() + (r.height() - kCloseSize) / 2,
                 kCloseSize, kCloseSize);
}

QRect TabStrip::newTabRect() const
{
    const int used = qMin(tabWidth() * int(m_tabs.size()), available());
    return QRect(kLeftMargin + used, kNewTabTop, kNewTabWidth, kHeight - kNewTabTop);
}

bool TabStrip::closeShown(int index) const
{
    if (index == m_current)
        return true;
    return index == m_hover && tabWidth() >= kCloseMinWidth;
}

int TabStrip::tabAt(const QPoint &pos) const
{
    if (pos.x() < kLeftMargin || pos.x() >= kLeftMargin + available())
        return -1;
    if (pos.y() < kInactiveTop - 2 || pos.y() >= kHeight)
        return -1;
    // The selected tab first, being drawn over its neighbours
    if (m_current >= 0 && tabRect(m_current).contains(pos))
        return m_current;
    for (int i = 0; i < m_tabs.size(); ++i) {
        if (tabRect(i).adjusted(0, 0, kTabGap, 0).contains(pos))
            return i;
    }
    return -1;
}

int TabStrip::insertionAt(int x) const
{
    const int left = x - kLeftMargin + m_scroll;
    return qBound(0, qRound(double(left) / tabWidth()), int(m_tabs.size()));
}

void TabStrip::paintTab(QPainter &painter, int index, const QRect &rect) const
{
    const Tab &tab = m_tabs.at(index);
    const bool selected = index == m_current;
    const bool hot = !selected && index == m_hover;
    const QRectF r = QRectF(rect).adjusted(0.5, 0.5, -0.5, 0);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    QLinearGradient fill(r.topLeft(), r.bottomLeft());
    if (selected) {
        fill.setColorAt(0.0, kSelectedFillTop);
        fill.setColorAt(1.0, kSelectedFillBottom);
    } else if (hot) {
        fill.setColorAt(0.0, kHotTop);
        fill.setColorAt(0.5, kHotMid);
        fill.setColorAt(0.51, kHotLow);
        fill.setColorAt(1.0, kHotBottom);
    } else {
        fill.setColorAt(0.0, kIdleTop);
        fill.setColorAt(1.0, kIdleBottom);
    }
    painter.fillPath(tabShape(r), fill);

    // The white inner edge Windows 7 gives its tabs and glass buttons
    if (!selected) {
        painter.setPen(QPen(kBevel, 1));
        painter.drawPath(tabOutline(r.adjusted(1, 1, -1, 0)));
    }

    QColor border = kIdleBorder;
    if (selected)
        border = kSelectedBorder;
    else if (hot)
        border = kHotBorder;
    painter.setPen(QPen(border, 1));
    painter.drawPath(tabOutline(r));
    painter.restore();

    // The icon and the name, the name stopping short of the close button
    const int iconTop = rect.top() + (rect.height() - kIconSize) / 2;
    const QRect iconRect(rect.left() + kPadding, iconTop, kIconSize, kIconSize);
    tab.icon.paint(&painter, iconRect);

    int textRight = rect.right() - kPadding;
    if (closeShown(index))
        textRight = closeRect(index).left() - 3;
    const QRect textRect(iconRect.right() + 6, rect.top(), textRight - iconRect.right() - 6,
                         rect.height());
    if (textRect.width() > 4) {
        painter.setPen(selected ? QColor(Qt::black) : kText);
        const QString text = fontMetrics().elidedText(tab.text, Qt::ElideRight,
                                                      textRect.width());
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, text);
    }

    if (closeShown(index)) {
        const bool closeHot = index == m_hover && m_hoverClose;
        paintClose(painter, closeRect(index), selected, closeHot, m_pressedClose == index);
    }
}

void TabStrip::paintClose(QPainter &painter, const QRect &rect, bool selected,
                          bool hot, bool pressed) const
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    QColor cross(0x55, 0x55, 0x55);
    if (!selected)
        cross = QColor(0x4A, 0x4A, 0x4A);

    if (hot || pressed) {
        // Windows 7's red close button, in small
        const QRectF box = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
        QLinearGradient red(box.topLeft(), box.bottomLeft());
        if (pressed) {
            red.setColorAt(0.0, QColor(0xC8, 0x6A, 0x56));
            red.setColorAt(1.0, QColor(0x9E, 0x26, 0x10));
        } else {
            red.setColorAt(0.0, QColor(0xEC, 0xA8, 0x97));
            red.setColorAt(0.5, QColor(0xD7, 0x5D, 0x43));
            red.setColorAt(1.0, QColor(0xC2, 0x3F, 0x24));
        }
        painter.setPen(QPen(QColor(0x8C, 0x2E, 0x1C), 1));
        painter.setBrush(red);
        painter.drawRoundedRect(box, 2, 2);
        cross = Qt::white;
    }

    const QPointF c = QRectF(rect).center();
    painter.setPen(QPen(cross, hot || pressed ? 1.8 : 1.5, Qt::SolidLine, Qt::RoundCap));
    constexpr qreal arm = 3.2;
    painter.drawLine(QPointF(c.x() - arm, c.y() - arm), QPointF(c.x() + arm, c.y() + arm));
    painter.drawLine(QPointF(c.x() - arm, c.y() + arm), QPointF(c.x() + arm, c.y() - arm));
    painter.restore();
}

void TabStrip::paintNewTab(QPainter &painter) const
{
    const QRect rect = newTabRect();
    const QRectF r = QRectF(rect).adjusted(0.5, 0.5, -0.5, 0);
    const bool hot = m_hoverNew || m_pressedNew;

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient fill(r.topLeft(), r.bottomLeft());
    if (hot) {
        fill.setColorAt(0.0, kHotTop);
        fill.setColorAt(0.5, kHotMid);
        fill.setColorAt(0.51, kHotLow);
        fill.setColorAt(1.0, kHotBottom);
    } else {
        // Fainter than a tab, a stub waiting to become one as Internet
        // Explorer's was
        QColor top = kIdleTop;
        QColor bottom = kIdleBottom;
        top.setAlpha(110);
        bottom.setAlpha(90);
        fill.setColorAt(0.0, top);
        fill.setColorAt(1.0, bottom);
    }
    painter.fillPath(tabShape(r), fill);
    QColor border = hot ? kHotBorder : kIdleBorder;
    if (!hot)
        border.setAlpha(110);
    painter.setPen(QPen(border, 1));
    painter.drawPath(tabOutline(r));

    const QPointF c = r.center() + QPointF(0, 0.5);
    painter.setPen(QPen(QColor(0x2E, 0x2E, 0x2E, hot ? 255 : 210), 1.6, Qt::SolidLine,
                        Qt::FlatCap));
    painter.drawLine(QPointF(c.x() - 4, c.y()), QPointF(c.x() + 4, c.y()));
    painter.drawLine(QPointF(c.x(), c.y() - 4), QPointF(c.x(), c.y() + 4));
    painter.restore();
}

void TabStrip::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setClipRect(QRect(kLeftMargin, 0, available() + 1, kHeight));

    // Right to left, so each tab's left edge lies over its neighbour's right
    for (int i = m_tabs.size() - 1; i >= 0; --i) {
        if (i == m_current)
            continue;
        paintTab(painter, i, tabRect(i));
    }
    if (m_current >= 0)
        paintTab(painter, m_current, tabRect(m_current));

    // The gap another window's tab would drop into, in the hot outline's blue
    if (m_insertAt >= 0) {
        const int x = qBound(kLeftMargin, kLeftMargin + m_insertAt * tabWidth() - m_scroll
                                              - kTabGap / 2 - 1,
                             kLeftMargin + available() - 2);
        painter.fillRect(QRect(x, kInactiveTop - 2, 2, kHeight - kInactiveTop + 2), kHotBorder);
    }

    painter.setClipping(false);
    paintNewTab(painter);
}

void TabStrip::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    ensureVisible(m_current);
    Q_EMIT currentTabMoved();
}

bool TabStrip::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const QPoint pos = help->pos();
        QString text;
        if (newTabRect().contains(pos)) {
            text = tr("New tab (Ctrl+T)");
        } else {
            const int index = tabAt(pos);
            if (index >= 0 && closeShown(index) && closeRect(index).contains(pos))
                text = tr("Close tab (Ctrl+W)");
            else if (index >= 0)
                text = m_tabs.at(index).toolTip;
        }
        if (text.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(help->globalPos(), text, this);
        return true;
    }
    return QWidget::event(event);
}

void TabStrip::updateHover(const QPoint &pos)
{
    const int hover = tabAt(pos);
    const bool hoverClose = hover >= 0 && closeShown(hover) && closeRect(hover).contains(pos);
    const bool hoverNew = newTabRect().contains(pos);
    if (hover == m_hover && hoverClose == m_hoverClose && hoverNew == m_hoverNew)
        return;
    m_hover = hover;
    // The close button only shows on a hovered tab, so it is looked for again
    // once the tab counts as hovered
    m_hoverClose = hover >= 0 && closeShown(hover) && closeRect(hover).contains(pos);
    m_hoverNew = hoverNew;
    update();
}

void TabStrip::mousePressEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();

    if (event->button() == Qt::MiddleButton) {
        const int index = tabAt(pos);
        if (index >= 0) {
            Q_EMIT closeRequested(index);
            event->accept();
        } else {
            event->ignore();
        }
        return;
    }

    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }

    if (newTabRect().contains(pos)) {
        m_pressedNew = true;
        update();
        event->accept();
        return;
    }

    const int index = tabAt(pos);
    if (index < 0) {
        // The empty part of the strip is glass, and moves the window
        event->ignore();
        return;
    }

    if (closeShown(index) && closeRect(index).contains(pos)) {
        m_pressedClose = index;
        update();
        event->accept();
        return;
    }

    if (index != m_current) {
        m_current = index;
        ensureVisible(index);
        update();
        Q_EMIT tabClicked(index);
        Q_EMIT currentTabMoved();
    }
    m_pressIndex = index;
    m_pressPos = pos;
    m_dragOffset = pos.x() - slotRect(index).left();
    event->accept();
}

void TabStrip::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();

    if (m_pressIndex >= 0 && (event->buttons() & Qt::LeftButton)) {
        if (!m_dragging
            && (pos - m_pressPos).manhattanLength() >= QApplication::startDragDistance())
            m_dragging = true;

        if (m_dragging) {
            // Where the pointer holds the tab, which stays under it from here on
            const QPoint grab(m_dragOffset, m_pressPos.y());

            // The only tab is the window's handle, as in Windows 11, carrying
            // the whole window along and into another one's row
            if (m_tabs.size() == 1) {
                const QPoint press = m_pressPos;
                endDrag();
                Q_EMIT windowDragRequested(press);
                return;
            }

            // Far enough off the strip, the tab comes away as a window
            if (pos.y() < -kTearDistance || pos.y() > height() + kTearDistance) {
                const int index = m_pressIndex;
                endDrag();
                Q_EMIT tearOffRequested(index, grab);
                return;
            }

            m_dragX = pos.x();
            const int w = tabWidth();
            const int left = m_dragX - m_dragOffset - kLeftMargin + m_scroll;
            const int slot = qBound(0, qRound(double(left) / w), int(m_tabs.size()) - 1);
            if (slot != m_pressIndex) {
                const int from = m_pressIndex;
                m_tabs.move(from, slot);
                m_current = slot;
                m_pressIndex = slot;
                Q_EMIT tabMoved(from, slot);
            }
            update();
            Q_EMIT currentTabMoved();
            return;
        }
    }

    updateHover(pos);
    QWidget::mouseMoveEvent(event);
}

void TabStrip::mouseReleaseEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();

    if (event->button() == Qt::LeftButton) {
        if (m_pressedNew) {
            m_pressedNew = false;
            update();
            if (newTabRect().contains(pos))
                Q_EMIT newTabRequested();
            return;
        }
        if (m_pressedClose >= 0) {
            const int index = m_pressedClose;
            m_pressedClose = -1;
            update();
            if (index < m_tabs.size() && closeRect(index).contains(pos))
                Q_EMIT closeRequested(index);
            return;
        }
        endDrag();
        updateHover(pos);
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void TabStrip::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    const QPoint pos = event->position().toPoint();
    // Internet Explorer's gesture, a double click on the empty strip being a new
    // tab, which also keeps the glass from taking it as a maximize
    if (tabAt(pos) < 0 && !newTabRect().contains(pos))
        Q_EMIT newTabRequested();
    event->accept();
}

void TabStrip::leaveEvent(QEvent *event)
{
    m_hover = -1;
    m_hoverClose = false;
    m_hoverNew = false;
    update();
    QWidget::leaveEvent(event);
}

void TabStrip::wheelEvent(QWheelEvent *event)
{
    if (!overflowing()) {
        event->ignore();
        return;
    }
    const QPoint delta = event->angleDelta();
    const int step = delta.y() != 0 ? delta.y() : delta.x();
    m_scroll -= step / 2;
    clampScroll();
    updateHover(event->position().toPoint());
    update();
    Q_EMIT currentTabMoved();
    event->accept();
}

void TabStrip::contextMenuEvent(QContextMenuEvent *event)
{
    if (newTabRect().contains(event->pos())) {
        Q_EMIT contextMenuRequested(-1, event->globalPos());
        return;
    }
    Q_EMIT contextMenuRequested(tabAt(event->pos()), event->globalPos());
}

void TabStrip::dragEnterEvent(QDragEnterEvent *event)
{
    const QMimeData *data = event->mimeData();
    if (data->hasUrls() || data->hasFormat(tabMimeType()))
        event->acceptProposedAction();
    else
        event->ignore();
}

void TabStrip::dragMoveEvent(QDragMoveEvent *event)
{
    // Another window's tab goes in between tabs, and switches to none of them
    if (event->mimeData()->hasFormat(tabMimeType())) {
        const int at = insertionAt(qRound(event->position().x()));
        if (at != m_insertAt) {
            m_insertAt = at;
            update();
        }
        event->setDropAction(Qt::MoveAction);
        event->accept();
        return;
    }

    const int index = tabAt(event->position().toPoint());
    if (index != m_dropIndex) {
        m_dropIndex = index;
        m_hover = index;
        update();
        if (index >= 0)
            m_dropSwitch.start();
        else
            m_dropSwitch.stop();
    }
    if (index >= 0)
        event->acceptProposedAction();
    else
        event->ignore();
}

void TabStrip::dragLeaveEvent(QDragLeaveEvent *event)
{
    m_dropSwitch.stop();
    m_dropIndex = -1;
    m_insertAt = -1;
    m_hover = -1;
    update();
    QWidget::dragLeaveEvent(event);
}

void TabStrip::dropEvent(QDropEvent *event)
{
    m_dropSwitch.stop();
    if (event->mimeData()->hasFormat(tabMimeType())) {
        const int at = insertionAt(qRound(event->position().x()));
        m_insertAt = -1;
        update();
        Q_EMIT tabWindowDropped(event, at);
        return;
    }

    const int index = tabAt(event->position().toPoint());
    m_dropIndex = -1;
    m_hover = -1;
    update();
    if (index < 0) {
        event->ignore();
        return;
    }
    Q_EMIT tabDropped(event, index);
}

void TabStrip::endDrag()
{
    const bool wasDragging = m_dragging;
    m_pressIndex = -1;
    m_dragging = false;
    if (wasDragging) {
        ensureVisible(m_current);
        update();
        Q_EMIT currentTabMoved();
    }
}
