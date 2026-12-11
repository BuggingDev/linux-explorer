#include "buttons.h"

#include "arrows.h"
#include "artwork.h"
#include "text.h"

#include <QPainter>
#include <QPixmap>
#include <QStyleOptionToolButton>

namespace Aero {

namespace {

QString &hoverArt()
{
    static QString path;
    return path;
}

QString &pressedArt()
{
    static QString path;
    return path;
}

} // namespace

MenuButton::MenuButton(const QString &text, QWidget *parent)
    : QToolButton(parent)
{
    setText(text);
    setPopupMode(QToolButton::InstantPopup);
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setIconSize(QSize(16, 16));
    setCursor(Qt::PointingHandCursor);
    setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; }"));
    setPointSize(this, 9);
}

void MenuButton::setPillArt(const QString &hover, const QString &pressed)
{
    hoverArt() = hover;
    pressedArt() = pressed;
}

void MenuButton::setColor(const QColor &normal)
{
    m_normal = normal;
    update();
}

void MenuButton::setShowArrow(bool show)
{
    m_showArrow = show;
    updateGeometry();
    update();
}

QSize MenuButton::sizeHint() const
{
    const QFontMetrics metrics(font());
    const QString label = commandLabel();
    const int arrowWidth = m_showArrow ? kSpacing + kArrowWidth : 0;
    const int iconWidth = commandIconWidth();
    const int gap = iconWidth > 0 && !label.isEmpty() ? kSpacing : 0;
    const int width = 2 * kPadding + iconWidth + gap + metrics.horizontalAdvance(label) + arrowWidth;
    // Never shorter than the hover pill, or the painter clips it
    const int height = qMax(metrics.height() + 4, kPillHeight);
    return QSize(width, height);
}

QString MenuButton::commandLabel() const
{
    return toolButtonStyle() == Qt::ToolButtonIconOnly ? QString() : text();
}

int MenuButton::commandIconWidth() const
{
    return toolButtonStyle() == Qt::ToolButtonTextOnly || icon().isNull() ? 0 : iconSize().width();
}

void MenuButton::enterEvent(QEnterEvent *e)
{
    update();
    QToolButton::enterEvent(e);
}

void MenuButton::leaveEvent(QEvent *e)
{
    update();
    QToolButton::leaveEvent(e);
}

void MenuButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);

    // Painted rather than left to a stylesheet hover rule, this class never
    // chaining to the base paintEvent, and isDown stays true for as long as an
    // InstantPopup button's menu is open
    if (isEnabled() && (isDown() || isChecked() || underMouse())) {
        const QPixmap pill = art(isDown() || isChecked() ? pressedArt() : hoverArt());
        // At its own height and centred, since stretching softens the corners
        if (!pill.isNull()) {
            const QRect pillRect(0, (height() - pill.height()) / 2, width(), pill.height());
            drawStretchedBetweenCaps(&p, pillRect, pill, kPillCap);
        }
    }

    const QString label = commandLabel();
    const int iconWidth = commandIconWidth();
    int textLeft = qMax(0, kPadding + (width() - sizeHint().width()) / 2);
    const bool enabled = isEnabled();
    if (iconWidth > 0) {
        const QSize size = iconSize();
        icon().paint(&p, QRect(textLeft, (height() - size.height()) / 2,
                               iconWidth, size.height()),
                     Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
        textLeft += iconWidth + (label.isEmpty() ? 0 : kSpacing);
    }

    const QColor color = enabled ? m_normal : palette().color(QPalette::Disabled, QPalette::ButtonText);
    p.setFont(font());
    p.setPen(color);
    const int textWidth = QFontMetrics(font()).horizontalAdvance(label);
    p.drawText(QRect(textLeft, 0, textWidth, height()),
               Qt::AlignLeft | Qt::AlignVCenter, label);

    QStyleOptionToolButton option;
    initStyleOption(&option);
    if (hasFocus() && option.state.testFlag(QStyle::State_KeyboardFocusChange)) {
        p.setPen(QPen(color, 1, Qt::DotLine));
        p.drawRoundedRect(rect().adjusted(2, 2, -3, -3), 2, 2);
    }

    if (!m_showArrow)
        return;

    const QPixmap arrow = arrowPixmap(Qt::DownArrow, color, kArrowWidth);
    const QSizeF arrowSize = arrow.deviceIndependentSize();
    const qreal arrowX = textLeft + textWidth + kSpacing;
    const qreal arrowY = (height() - arrowSize.height()) / 2.0 + 1;
    p.drawPixmap(QPointF(arrowX, arrowY), arrow);
}

QToolButton *commandBarButton(const QIcon &icon, const QString &toolTip)
{
    auto *button = new QToolButton;
    button->setCursor(Qt::PointingHandCursor);
    // The indicator too, for a button that opens a menu
    button->setStyleSheet(
        QStringLiteral("QToolButton { border: none; background: transparent; }"
                       "QToolButton::menu-indicator { image: none; }"));
    button->setIcon(icon);
    button->setToolTip(toolTip);
    return button;
}

ChevronButton::ChevronButton(QWidget *parent)
    : QToolButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(20, 20);
    setFocusPolicy(Qt::NoFocus);
    setStyleSheet(
        QStringLiteral("QToolButton { border: 1px solid %1; border-radius: 10px;"
                       " background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
                       " stop:0 %2, stop:1 %3); }"
                       "QToolButton:hover { background: %4; }"
                       "QToolButton:pressed { background: %5; }")
            .arg(QLatin1String(Palette::GlassBorder),
                 QLatin1String(Palette::GlassTop),
                 QLatin1String(Palette::GlassBottom),
                 QLatin1String(Palette::GlassHover),
                 QLatin1String(Palette::GlassPressed)));
}

void ChevronButton::paintEvent(QPaintEvent *e)
{
    QToolButton::paintEvent(e);   // the stylesheet's round bevel
    QPainter p(this);
    const QPixmap arrow = arrowPixmap(isChecked() ? Qt::UpArrow : Qt::DownArrow,
                                      Palette::rgb(Palette::LinkText));
    const QSizeF arrowSize = arrow.deviceIndependentSize();
    const qreal arrowX = (width() - arrowSize.width()) / 2.0;
    const qreal arrowY = (height() - arrowSize.height()) / 2.0;
    p.drawPixmap(QPointF(arrowX, arrowY), arrow);
}

} // namespace Aero
