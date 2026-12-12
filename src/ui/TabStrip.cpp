#include "TabStrip.h"

#include "aero/text.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDataStream>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHelpEvent>
#include <QLinearGradient>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>
#include <QWindow>

namespace {

// Lined up with the navigation controls below.
constexpr int kLeftMargin = 6;
constexpr int kRightMargin = 6;

// Tabs scroll once there is too little space to keep the names readable.
constexpr int kMaxTabWidth = 202;
constexpr int kMinTabWidth = 124;
constexpr int kTabGap = 1;

// The selected tab stands a few pixels taller than the rest, as on Windows 7
constexpr int kInactiveTop = 4;
constexpr int kSelectedTop = 2;

constexpr int kNewTabWidth = 30;
constexpr int kNewTabTop = 6;
constexpr int kOverflowWidth = 25;
constexpr int kControls = kLeftMargin + kRightMargin + kNewTabWidth + kTabGap;

constexpr int kCloseSize = 16;
constexpr int kIconSize = 16;
constexpr int kPadding = 9;
constexpr int kRadius = 5;

// Changing tabs raises the frame, never the baseline of the content.
constexpr int kCenterY = (TabStrip::kHeight + kInactiveTop) / 2;

QRect buttonInTab(const QRect &rect)
{
    return QRect(rect.right() - 6 - kCloseSize, kCenterY - kCloseSize / 2,
                 kCloseSize, kCloseSize);
}

// How long a file drag has to rest on a tab before it switches to it
constexpr int kDropSwitchDelay = 600;

// How long another window's drag has to rest on this strip before this
// window comes to the front of the others it is over
constexpr int kRaiseDelay = 450;

// Windows 7's tab colours: the resting tabs left partly see-through so
// the glass behind them still shows, as through Internet Explorer's
// tabs, the hovered one lit the way Aero glass lights under the pointer
const QColor kIdleBorder(70, 92, 115, 140);
const QColor kIdleTop(239, 246, 253, 215);
const QColor kIdleBottom(175, 201, 225, 190);
const QColor kHotBorder(95, 167, 227, 235);
const QColor kHotTop(255, 255, 255, 246);
const QColor kHotMid(204, 232, 255, 242);
const QColor kHotLow(183, 221, 253, 240);
const QColor kHotBottom(168, 218, 246, 238);
const QColor kBevel(255, 255, 255, 160);
const QColor kText(38, 52, 66);

const QColor kSelectedFillTop(255, 255, 255, 250);
const QColor kSelectedFillMid(248, 252, 255, 253);
const QColor kSelectedFillLow(234, 244, 253, 250);
const QColor kSelectedFillBottom(222, 237, 250, 248);
const QColor kSelectedBorder(70, 97, 126, 195);

// The inner highlight runs around the top and sides of a tab.
QPainterPath tabOutline(const QRectF &r)
{
    QPainterPath path;
    path.moveTo(r.left(), r.bottom());
    constexpr qreal inset = 1;
    path.lineTo(r.left() + inset, r.top() + kRadius);
    path.quadTo(r.left() + inset, r.top(), r.left() + inset + kRadius, r.top());
    path.lineTo(r.right() - inset - kRadius, r.top());
    path.quadTo(r.right() - inset, r.top(), r.right() - inset, r.top() + kRadius);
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
    });

    m_raiseTimer.setSingleShot(true);
    m_raiseTimer.setInterval(kRaiseDelay);
    connect(&m_raiseTimer, &QTimer::timeout, this, [this] { window()->raise(); });

    m_pulseTimer.setInterval(90);
    connect(&m_pulseTimer, &QTimer::timeout, this, [this] {
        m_pulseOn = !m_pulseOn;
        update();
    });

    m_flashTimer.setSingleShot(true);
    m_flashTimer.setInterval(700);
    connect(&m_flashTimer, &QTimer::timeout, this, [this] {
        m_flashFirst = m_flashLast = -1;
        update();
    });

    m_animTimer.setInterval(16);
    connect(&m_animTimer, &QTimer::timeout, this, &TabStrip::animTick);

    m_edgeTimer.setInterval(120);
    connect(&m_edgeTimer, &QTimer::timeout, this, &TabStrip::edgeScrollStep);
}

void TabStrip::startAnim()
{
    if (!m_animTimer.isActive())
        m_animTimer.start();
}

bool TabStrip::animSettled() const
{
    for (qreal v : m_glide) {
        if (v != 0.0)
            return false;
    }
    for (qreal v : m_open) {
        if (v < 1.0)
            return false;
    }
    for (int i = 0; i < m_tabs.size(); ++i) {
        const qreal target = closeShown(i) ? 1.0 : 0.0;
        if (m_closeFade.value(i, target) != target)
            return false;
    }
    if (m_insertAt >= 0 && m_ghostX >= 0) {
        const qreal target = kLeftMargin + m_insertAt * tabWidth() - m_scroll;
        if (qAbs(m_ghostX - target) > 0.5)
            return false;
    }
    return true;
}

void TabStrip::animTick()
{
    for (qreal &v : m_glide) {
        v += (0.0 - v) * 0.30;
        if (qAbs(v) < 0.4)
            v = 0.0;
    }
    for (qreal &v : m_open) {
        if (v < 1.0) {
            v += (1.0 - v) * 0.30 + 0.015;
            if (v > 1.0)
                v = 1.0;
        }
    }
    for (int i = 0; i < m_tabs.size() && i < m_closeFade.size(); ++i) {
        qreal &v = m_closeFade[i];
        const qreal target = closeShown(i) ? 1.0 : 0.0;
        v += (target - v) * 0.35;
        if (qAbs(target - v) < 0.02)
            v = target;
    }
    if (m_insertAt >= 0 && m_ghostX >= 0) {
        const qreal target = kLeftMargin + m_insertAt * tabWidth() - m_scroll;
        if (qAbs(m_ghostX - target) > 0.5)
            m_ghostX += (target - m_ghostX) * 0.32;
        else
            m_ghostX = target;
    }
    update();
    if (animSettled())
        m_animTimer.stop();
}

QSize TabStrip::sizeHint() const
{
    return QSize(kLeftMargin + kMaxTabWidth + kNewTabWidth + kRightMargin, kHeight);
}

QSize TabStrip::minimumSizeHint() const
{
    return QSize(kControls + kMinTabWidth + kOverflowWidth, kHeight);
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
    startAnim();
    update();
}

void TabStrip::insertTab(int index, const QIcon &icon, const QString &text,
                         const QString &toolTip)
{
    index = qBound(0, index, int(m_tabs.size()));
    m_tabs.insert(index, Tab{icon, text, toolTip});
    m_glide.insert(index, 0.0);
    m_open.insert(index, 0.0);
    m_closeFade.insert(index, 0.0);
    if (m_current < 0)
        m_current = 0;
    else if (index <= m_current && m_tabs.size() > 1)
        ++m_current;
    clampScroll();
    startAnim();
    update();
}

void TabStrip::removeTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    endDrag();
    const int oldWidth = tabWidth();
    const int oldScroll = m_scroll;
    m_tabs.removeAt(index);
    m_glide.removeAt(index);
    m_open.removeAt(index);
    m_closeFade.removeAt(index);
    if (m_tabs.isEmpty())
        m_current = -1;
    else if (index < m_current || m_current >= m_tabs.size())
        m_current = qMax(0, m_current - 1);
    m_hover = -1;
    m_hoverClose = false;
    clampScroll();
    // Closing at the end of a scrolled strip may move the viewport too.
    // Start each tab where it was actually painted, including on rapid closes.
    const int w = tabWidth();
    for (int i = 0; i < m_glide.size(); ++i) {
        const int oldLeft = (i < index ? i : i + 1) * oldWidth - oldScroll;
        const int newLeft = i * w - m_scroll;
        m_glide[i] = qBound(-qreal(w), m_glide[i] + oldLeft - newLeft, qreal(w));
    }
    startAnim();
    update();
}

void TabStrip::setTab(int index, const QIcon &icon, const QString &text,
                      const QString &toolTip)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    m_tabs[index] = Tab{icon, text, toolTip};
    update();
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
    return qMax(0, width() - kControls - (overflowing() ? kOverflowWidth : 0));
}

int TabStrip::tabWidth() const
{
    if (m_tabs.isEmpty())
        return kMaxTabWidth;
    const int room = available();
    const int visible = qBound(1, room / kMinTabWidth, int(m_tabs.size()));
    return qBound(kMinTabWidth, room / visible, kMaxTabWidth);
}

bool TabStrip::overflowing() const
{
    return kMinTabWidth * m_tabs.size() > width() - kControls;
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
    } else {
        // Hit testing and painting must use the same moving rectangle.
        rect.translate(qRound(m_glide.value(index)), 0);
    }
    return rect;
}

QRect TabStrip::closeRect(int index) const
{
    return buttonInTab(tabRect(index));
}

QRect TabStrip::newTabRect() const
{
    const int used = qMin(tabWidth() * int(m_tabs.size()), available());
    return QRect(kLeftMargin + used, kNewTabTop, kNewTabWidth, kHeight - kNewTabTop);
}

QRect TabStrip::overflowRect() const
{
    if (!overflowing())
        return {};
    return QRect(newTabRect().right() + 1, kNewTabTop, kOverflowWidth, kHeight - kNewTabTop);
}

void TabStrip::showOpenTabs()
{
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    for (int i = 0; i < m_tabs.size(); ++i) {
        const auto &tab = m_tabs.at(i);
        QString label = menu.fontMetrics().elidedText(tab.text.simplified(), Qt::ElideMiddle, 380);
        label.replace(QLatin1Char('&'), QStringLiteral("&&"));
        auto *action = menu.addAction(tab.icon, label);
        action->setToolTip(tab.toolTip.toHtmlEscaped());
        action->setCheckable(true);
        action->setChecked(i == m_current);
        action->setData(i);
    }
    if (auto *action = menu.exec(mapToGlobal(overflowRect().bottomLeft()))) {
        const int index = action->data().toInt();
        setCurrentIndex(index);
        Q_EMIT tabClicked(index);
    }
}

bool TabStrip::closeShown(int index) const
{
    return index == m_current || index == m_hover;
}

int TabStrip::tabAt(const QPoint &pos) const
{
    if (pos.x() < kLeftMargin || pos.x() >= kLeftMargin + available())
        return -1;
    if (pos.y() < kSelectedTop || pos.y() >= kHeight)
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

QString TabStrip::dragLabel(const QMimeData *data) const
{
    if (!data || !data->hasFormat(tabMimeType()))
        return {};
    QDataStream stream(data->data(tabMimeType()));
    qint64 pid = 0;
    quintptr address = 0;
    QString label;
    stream >> pid >> address >> label;
    return stream.status() == QDataStream::Ok ? label : QString();
}

void TabStrip::flashRange(int first, int last)
{
    m_flashFirst = qMax(0, first);
    m_flashLast = qMin(last, count() - 1);
    if (m_flashLast < m_flashFirst) {
        m_flashFirst = m_flashLast = -1;
        return;
    }
    m_flashTimer.start();
    update();
}

void TabStrip::paintTab(QPainter &painter, int index, const QRect &rect) const
{
    const Tab &tab = m_tabs.at(index);
    const bool selected = index == m_current;
    const bool hot = !selected && index == m_hover;
    const QRectF r = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    QLinearGradient fill(r.topLeft(), r.bottomLeft());
    if (selected) {
        fill.setColorAt(0.0, kSelectedFillTop);
        fill.setColorAt(0.48, kSelectedFillMid);
        fill.setColorAt(0.55, kSelectedFillLow);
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
    {
        QColor bevel = kBevel;
        if (selected)
            bevel.setAlpha(185);
        painter.setPen(QPen(bevel, 1));
        painter.drawPath(tabOutline(r.adjusted(1, 1, -1, 0)));
    }

    QColor border = kIdleBorder;
    if (selected)
        border = kSelectedBorder;
    else if (hot)
        border = kHotBorder;
    painter.setPen(QPen(border, 1));
    // The selected tab runs into the content below it, so it has no
    // bottom edge; the resting tabs sit on the glass with theirs
    painter.drawPath(selected ? tabOutline(r) : tabShape(r));
    painter.restore();

    // The icon and the name, the name stopping short of the close button
    const int iconTop = kCenterY - kIconSize / 2;
    const QRect iconRect(rect.left() + kPadding, iconTop, kIconSize, kIconSize);
    tab.icon.paint(&painter, iconRect);

    // The close cross laid out in the rect this paint was handed: a tab
    // gliding home is drawn displaced from its slot, and its cross
    // travels with it
    const QRect paintCloseRect = buttonInTab(rect);
    // Reserve the cross while it fades so hovering never re-elides the label.
    const int textLeft = iconRect.right() + 7;
    const QRect textRect(textLeft, kInactiveTop, paintCloseRect.left() - 4 - textLeft,
                         kHeight - kInactiveTop);
    if (textRect.width() > 4) {
        painter.setPen(selected ? QColor(Qt::black)
                                : (hot ? QColor(25, 35, 45) : kText));
        const QString text = fontMetrics().elidedText(tab.text, Qt::ElideRight,
                                                      textRect.width());
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, text);
    }

    const qreal fade = m_closeFade.value(index, 0.0);
    if (fade > 0.01) {
        const bool closeHot = index == m_hover && m_hoverClose;
        paintClose(painter, paintCloseRect, selected, closeHot,
                   m_pressedClose == index, fade);
    }
}

void TabStrip::paintClose(QPainter &painter, const QRect &rect, bool selected,
                          bool hot, bool pressed, qreal fade) const
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const auto faded = [fade](const QColor &c) {
        QColor out = c;
        out.setAlphaF(out.alphaF() * fade);
        return out;
    };

    QColor cross = faded(QColor(0x55, 0x55, 0x55));
    if (!selected)
        cross = faded(QColor(0x4A, 0x4A, 0x4A));

    if (hot || pressed) {
        // Windows 7's red close button, in small
        const QRectF box = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
        QLinearGradient red(box.topLeft(), box.bottomLeft());
        if (pressed) {
            red.setColorAt(0.0, faded(QColor(0xC8, 0x6A, 0x56)));
            red.setColorAt(1.0, faded(QColor(0x9E, 0x26, 0x10)));
        } else {
            red.setColorAt(0.0, faded(QColor(0xEC, 0xA8, 0x97)));
            red.setColorAt(0.5, faded(QColor(0xD7, 0x5D, 0x43)));
            red.setColorAt(1.0, faded(QColor(0xC2, 0x3F, 0x24)));
        }
        painter.setPen(QPen(faded(QColor(0x8C, 0x2E, 0x1C)), 1));
        painter.setBrush(red);
        painter.drawRoundedRect(box, 2, 2);
        cross = faded(Qt::white);
    }

    const QPointF c = QRectF(rect).center();
    painter.setPen(QPen(cross, hot || pressed ? 1.8 : 1.5, Qt::SolidLine, Qt::RoundCap));
    constexpr qreal arm = 3.2;
    painter.drawLine(QPointF(c.x() - arm, c.y() - arm), QPointF(c.x() + arm, c.y() + arm));
    painter.drawLine(QPointF(c.x() - arm, c.y() + arm), QPointF(c.x() + arm, c.y() - arm));
    painter.restore();
}

void TabStrip::paintButton(QPainter &painter, const QRect &rect, bool overflow) const
{
    const QRectF r = QRectF(rect).adjusted(2.5, 0.5, -1.5, -2.5);
    const bool pressed = !overflow && m_pressedNew;
    const bool hot = overflow ? m_hoverOverflow : m_hoverNew || pressed;

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient fill(r.topLeft(), r.bottomLeft());
    if (pressed) {
        fill.setColorAt(0, kHotBottom);
        fill.setColorAt(1, kHotMid);
    } else if (hot) {
        fill.setColorAt(0.0, kHotTop);
        fill.setColorAt(0.5, kHotMid);
        fill.setColorAt(0.51, kHotLow);
        fill.setColorAt(1.0, kHotBottom);
    } else {
        fill.setColorAt(0.0, kIdleTop);
        fill.setColorAt(0.5, QColor(223, 237, 249, 200));
        fill.setColorAt(0.52, QColor(178, 204, 227, 200));
        fill.setColorAt(1.0, kIdleBottom);
    }
    painter.setBrush(fill);
    painter.setPen(QPen(hot ? kHotBorder : kIdleBorder, 1));
    painter.drawRoundedRect(r, kRadius, kRadius);

    const QPointF c = r.center() + QPointF(0, pressed ? 1 : 0);
    const QColor ink(0x2E, 0x2E, 0x2E, hot ? 255 : 210);
    if (overflow) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawPolygon(QPolygonF{c + QPointF(-4, -1.5), c + QPointF(4, -1.5), c + QPointF(0, 2.5)});
    } else {
        painter.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::FlatCap));
        painter.drawLine(QPointF(c.x() - 4, c.y()), QPointF(c.x() + 4, c.y()));
        painter.drawLine(QPointF(c.x(), c.y() - 4), QPointF(c.x(), c.y() + 4));
    }
    painter.restore();
}

void TabStrip::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setClipRect(QRect(kLeftMargin, 0, available() + 1, kHeight));

    // The glass's own light along the empty row, so the frame keeps
    // its depth behind the tabs
    {
        QLinearGradient sheen(QPointF(0, 0), QPointF(0, kHeight));
        sheen.setColorAt(0.0, QColor(255, 255, 255, 30));
        sheen.setColorAt(0.45, QColor(255, 255, 255, 0));
        sheen.setColorAt(1.0, QColor(30, 50, 75, 16));
        painter.fillRect(QRect(0, 0, width(), kHeight), sheen);
    }

    // A tab on its way in tints the whole strip, so the landing strip is
    // obvious from anywhere in the window, not only at the insertion gap
    if (m_insertAt >= 0) {
        QColor wash = kHotBorder;
        wash.setAlpha(28);
        painter.fillRect(QRect(0, 0, width(), kHeight), wash);
    }

    // Each tab drawn where its glide has it, growing in through a clip
    // while it is new; the dragged tab alone follows the pointer
    const auto paintAnimated = [this, &painter](int i) {
        const QRect rect = tabRect(i);
        if (rect.right() < kLeftMargin || rect.left() >= kLeftMargin + available())
            return;
        const qreal open = m_open.value(i, 1.0);
        if (open < 1.0) {
            painter.save();
            painter.setClipRect(QRect(rect.left(), 0,
                                      qMax(1, qRound(rect.width() * open) - 1), kHeight),
                                Qt::IntersectClip);
            paintTab(painter, i, rect);
            painter.restore();
        } else {
            paintTab(painter, i, rect);
        }
    };

    // Right to left, so each tab's left edge lies over its neighbour's right
    for (int i = m_tabs.size() - 1; i >= 0; --i) {
        if (i == m_current)
            continue;
        paintAnimated(i);
    }
    if (m_current >= 0)
        paintAnimated(m_current);

    // Tabs a merge just brought in, outlined while the eye is directed
    if (m_flashFirst >= 0) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor flashBorder = kHotBorder;
        flashBorder.setAlpha(235);
        painter.setPen(QPen(flashBorder, 2));
        painter.setBrush(Qt::NoBrush);
        for (int i = m_flashFirst; i <= m_flashLast; ++i) {
            QPainterPath path;
            path.addRoundedRect(QRectF(tabRect(i)).adjusted(-1, -1, 1, 1),
                                kRadius + 1, kRadius + 1);
            painter.drawPath(path);
        }
        painter.restore();
    }

    // The gap another window's tab would drop into, in the hot outline's blue:
    // a ghost tab wearing the dragged tab's own name where it will land,
    // breathing gently so it reads as "here", with the insertion line on
    // its leading edge
    if (m_insertAt >= 0) {
        const int ghostLeft = m_ghostX >= 0
                                  ? qRound(m_ghostX)
                                  : kLeftMargin + m_insertAt * tabWidth() - m_scroll;
        const QRect ghost(ghostLeft, kInactiveTop, tabWidth() - kTabGap,
                          kHeight - kInactiveTop);
        if (ghost.right() > kLeftMargin && ghost.left() < kLeftMargin + available()) {
            const QRectF r = QRectF(ghost).adjusted(0.5, 0.5, -0.5, -0.5);
            QPainterPath path;
            path.addRoundedRect(r, kRadius, kRadius);

            QLinearGradient fill(r.topLeft(), r.bottomLeft());
            const int alpha = m_pulseOn ? 165 : 110;
            QColor top = kHotTop;
            top.setAlpha(alpha);
            QColor mid = kHotMid;
            mid.setAlpha(alpha);
            QColor bottom = kHotBottom;
            bottom.setAlpha(alpha);
            fill.setColorAt(0.0, top);
            fill.setColorAt(0.5, mid);
            fill.setColorAt(1.0, bottom);
            painter.fillPath(path, fill);
            painter.setPen(QPen(kHotBorder, 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);

            // The dragged tab's name, so it is plain whose tab is landing
            const QRect textRect = ghost.adjusted(kPadding + 2, 0, -kPadding, 0);
            if (textRect.width() > 4) {
                painter.setPen(kText);
                if (!m_dragLabel.isEmpty()) {
                    const QString text = fontMetrics().elidedText(
                        m_dragLabel, Qt::ElideRight, textRect.width());
                    painter.drawText(textRect,
                                     Qt::AlignVCenter | Qt::AlignCenter | Qt::TextSingleLine,
                                     text);
                } else {
                    // No name came with the drag: the plus says "a tab lands here"
                    const QPointF c = textRect.center();
                    painter.setPen(QPen(kText, 1.6, Qt::SolidLine, Qt::FlatCap));
                    painter.drawLine(QPointF(c.x() - 4, c.y()), QPointF(c.x() + 4, c.y()));
                    painter.drawLine(QPointF(c.x(), c.y() - 4), QPointF(c.x(), c.y() + 4));
                }
            }
        }

        const int x = qBound(kLeftMargin, ghostLeft - kTabGap / 2 - 1,
                             kLeftMargin + available() - 2);
        painter.fillRect(QRect(x, kInactiveTop - 2, 2, kHeight - kInactiveTop + 2), kHotBorder);
    }

    painter.setClipping(false);
    paintButton(painter, newTabRect(), false);
    if (overflowing())
        paintButton(painter, overflowRect(), true);
}

void TabStrip::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    ensureVisible(m_current);
}

bool TabStrip::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const QPoint pos = help->pos();
        QString text;
        if (newTabRect().contains(pos)) {
            text = tr("New tab (Ctrl+T)");
        } else if (overflowRect().contains(pos)) {
            text = tr("Show all tabs");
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
    const bool hoverOverflow = overflowRect().contains(pos);
    if (hover == m_hover && hoverClose == m_hoverClose && hoverNew == m_hoverNew
        && hoverOverflow == m_hoverOverflow)
        return;
    m_hover = hover;
    // The close button only shows on a hovered tab, so it is looked for again
    // once the tab counts as hovered
    m_hoverClose = hover >= 0 && closeShown(hover) && closeRect(hover).contains(pos);
    m_hoverNew = hoverNew;
    m_hoverOverflow = hoverOverflow;
    startAnim();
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
            // The empty glass is a grip: middle-dragging it moves the
            // window, as holding a title bar would, instead of the
            // autoscroll a scrollable area would answer with
            if (QWindow *handle = windowHandle())
                handle->startSystemMove();
            event->accept();
        }
        return;
    }

    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }

    if (overflowRect().contains(pos)) {
        event->accept();
        showOpenTabs();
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
    }
    m_pressIndex = index;
    m_pressPos = pos;
    m_dragOffset = pos.x() - tabRect(index).left();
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

            // Out of the strip vertically the tab tears off at once, to be
            // carried to another window and merged there, or let go back
            // here where it lands. (The press already made the grabbed tab
            // the current one, so this is every tab, open or not.)
            const bool outsideVertical = pos.y() < 0 || pos.y() >= height();
            if (outsideVertical) {
                const int index = m_pressIndex;
                endDrag();
                Q_EMIT tearOffRequested(index, grab);
                return;
            }

            // The only tab has nowhere to reorder to: dragged sideways it
            // moves the window instead, as in Windows 11, and only an exit
            // through the top or bottom tears it off, above.
            if (m_tabs.size() == 1) {
                const QPoint delta = pos - m_pressPos;
                if (qAbs(delta.x()) >= QApplication::startDragDistance()
                    && qAbs(delta.x()) > qAbs(delta.y())) {
                    endDrag();
                    Q_EMIT windowDragRequested(m_pressPos);
                }
                return;
            }

            // Past either end, or resting in an edge zone, an overflowing
            // strip scrolls under the held tab rather than tearing it off:
            // the timer keeps stepping while the pointer dwells there.
            const bool outsideHorizontal = pos.x() < 0 || pos.x() >= width();
            int direction = 0;
            if (overflowing()) {
                const int rightEdge = width() - kControls - kOverflowWidth;
                if (pos.x() <= kLeftMargin + 20 || (outsideHorizontal && pos.x() < 0))
                    direction = -1;
                else if (pos.x() >= rightEdge - 20
                         || (outsideHorizontal && pos.x() >= width()))
                    direction = 1;
            }
            m_edgeDirection = direction;
            if (direction != 0) {
                if (!m_edgeTimer.isActive()) {
                    edgeScrollStep();
                    m_edgeTimer.start();
                }
            } else {
                m_edgeTimer.stop();
            }

            m_dragX = qBound(0, pos.x(), width() - 1);
            moveDraggedTab();
            update();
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
    if (tabAt(pos) < 0 && !newTabRect().contains(pos) && !overflowRect().contains(pos))
        Q_EMIT newTabRequested();
    event->accept();
}

void TabStrip::leaveEvent(QEvent *event)
{
    m_hover = -1;
    m_hoverClose = false;
    m_hoverNew = false;
    m_hoverOverflow = false;
    startAnim();
    update();
    QWidget::leaveEvent(event);
}

void TabStrip::wheelEvent(QWheelEvent *event)
{
    if (!overflowing()) {
        event->ignore();
        return;
    }
    const QPoint pixels = event->pixelDelta();
    if (!pixels.isNull()) {
        m_scroll -= pixels.y() != 0 ? pixels.y() : pixels.x();
    } else {
        const QPoint delta = event->angleDelta();
        const int step = delta.y() != 0 ? delta.y() : delta.x();
        m_scroll -= qRound(step * tabWidth() / 120.0);
    }
    clampScroll();
    updateHover(event->position().toPoint());
    update();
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
    if (data->hasFormat(tabMimeType())) {
        // The ghost takes the dragged tab's name
        m_dragLabel = dragLabel(data);
    }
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
            if (m_ghostX < 0)
                m_ghostX = kLeftMargin + at * tabWidth() - m_scroll;
            else
                startAnim();
            update();
        }
        const QString label = dragLabel(event->mimeData());
        if (label != m_dragLabel) {
            m_dragLabel = label;
            update();
        }
        if (!m_raiseTimer.isActive())
            m_raiseTimer.start();
        if (!m_pulseTimer.isActive())
            m_pulseTimer.start();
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
    m_raiseTimer.stop();
    m_pulseTimer.stop();
    m_dropIndex = -1;
    m_insertAt = -1;
    m_ghostX = -1;
    m_dragLabel.clear();
    m_hover = -1;
    update();
    QWidget::dragLeaveEvent(event);
}

void TabStrip::dropEvent(QDropEvent *event)
{
    m_dropSwitch.stop();
    m_raiseTimer.stop();
    if (event->mimeData()->hasFormat(tabMimeType())) {
        const int at = insertionAt(qRound(event->position().x()));
        m_insertAt = -1;
        m_ghostX = -1;
        m_pulseTimer.stop();
        m_dragLabel.clear();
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

void TabStrip::moveDraggedTab()
{
    if (m_pressIndex < 0 || m_tabs.isEmpty())
        return;
    const int w = tabWidth();
    const int left = m_dragX - m_dragOffset - kLeftMargin + m_scroll;
    const int slot = qBound(0, qRound(double(left) / w), int(m_tabs.size()) - 1);
    if (slot == m_pressIndex)
        return;
    const int from = m_pressIndex;
    // The tabs in between start from where they stood and glide into
    // their new slots
    if (slot > from) {
        for (int i = from + 1; i <= slot && i < m_glide.size(); ++i)
            m_glide[i] += w;
    } else {
        for (int i = slot; i < from && i < m_glide.size(); ++i)
            m_glide[i] -= w;
    }
    m_tabs.move(from, slot);
    m_glide.move(from, slot);
    m_open.move(from, slot);
    m_closeFade.move(from, slot);
    m_current = slot;
    m_pressIndex = slot;
    startAnim();
    Q_EMIT tabMoved(from, slot);
}

void TabStrip::edgeScrollStep()
{
    if (m_pressIndex < 0 || m_edgeDirection == 0 || !overflowing())
        return;
    const int before = m_scroll;
    m_scroll += m_edgeDirection * tabWidth();
    clampScroll();
    if (m_scroll != before)
        moveDraggedTab();
    update();
}

void TabStrip::endDrag()
{
    m_edgeTimer.stop();
    m_edgeDirection = 0;
    const bool wasDragging = m_dragging;
    const int index = m_pressIndex;
    const int left = wasDragging ? tabRect(index).left() : 0;
    m_pressIndex = -1;
    m_dragging = false;
    if (wasDragging) {
        ensureVisible(m_current);
        if (index >= 0 && index < m_glide.size()) {
            m_glide[index] = left - slotRect(index).left();
            startAnim();
        }
        update();
    }
}
