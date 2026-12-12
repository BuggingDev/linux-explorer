#include "FileDrag.h"

#include <QApplication>
#include <QPainter>

void FileDrag::setPreview(QDrag *drag, const QIcon &icon, int count, qreal scale)
{
    // QDrag hotspots are in logical pixels. Keep the pointer clear of the
    // artwork, independent of the distance between the first and last row.
    const bool multiple = count > 1;
    const QString number = QString::number(count);
    QFont font = QApplication::font();
    font.setBold(true);
    font.setPixelSize(12);
    const int badge = qMax(20, QFontMetrics(font).horizontalAdvance(number) + 10);
    const QSize size(multiple ? 42 + badge : 48, multiple ? 54 : 48);
    QPixmap pixmap(size * scale);
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF tile(7.5, multiple ? 11.5 : 7.5, 39, 39);
    painter.setPen(QColor(79, 116, 154, 180));
    if (multiple) {
        painter.setBrush(QColor(210, 232, 252, 218));
        painter.drawRoundedRect(tile.translated(4, -4), 3, 3);
    }
    painter.setBrush(QColor(255, 255, 255, 230));
    painter.drawRoundedRect(tile, 3, 3);
    const auto image = icon.isNull() ? QIcon::fromTheme(QStringLiteral("text-x-generic")) : icon;
    image.paint(&painter, QRect(11, multiple ? 15 : 11, 32, 32));
    if (multiple) {
        const QRectF box(40.5, 1.5, badge, 19);
        QLinearGradient blue(box.topLeft(), box.bottomLeft());
        blue.setColorAt(0, QColor(53, 146, 220));
        blue.setColorAt(1, QColor(13, 76, 155));
        painter.setBrush(blue);
        painter.setPen(Qt::white);
        painter.drawRoundedRect(box, 9, 9);
        painter.setFont(font);
        painter.drawText(box, Qt::AlignCenter, number);
    }
    painter.end();
    drag->setPixmap(pixmap);
    drag->setHotSpot(QPoint(2, 2));
}
